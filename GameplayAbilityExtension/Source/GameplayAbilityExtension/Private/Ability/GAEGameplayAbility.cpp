#include "Ability/GAEGameplayAbility.h"

#include "AbilitySystemComponent.h"
#include "Ability/GAEAbilityTask_StateMachineTick.h"

UGAEGameplayAbility::UGAEGameplayAbility()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
    ReplicationPolicy = EGameplayAbilityReplicationPolicy::ReplicateYes;
    bServerRespectsRemoteAbilityCancellation = true;
}

const UGAEStateMachineDefinition* UGAEGameplayAbility::ResolveStateMachineDefinition() const
{
    return GetStateMachineDefinition();
}

bool UGAEGameplayAbility::HasGameplayEventTrigger(FGameplayTag Tag) const
{
    return AbilityTriggers.ContainsByPredicate([Tag](const FAbilityTriggerData& Trigger)
    {
        return Trigger.TriggerSource == EGameplayAbilityTriggerSource::GameplayEvent && Trigger.TriggerTag == Tag;
    });
}

const UGAEStateMachineDefinition* UGAEGameplayAbility::GetStateMachineDefinition() const
{
    if (!bInheritCompiledStateMachine)
    {
        return CompiledStateMachine;
    }

    const UClass* Parent = GetClass()->GetSuperClass();
    const UGAEGameplayAbility* ParentDefaults = Parent ? Parent->GetDefaultObject<UGAEGameplayAbility>() : nullptr;
    return ParentDefaults ? ParentDefaults->GetStateMachineDefinition() : nullptr;
}

FName UGAEGameplayAbility::GetCurrentStateName() const
{
    const UGAEStateMachineDefinition* Definition = ResolveStateMachineDefinition();
    return Definition && Definition->States.IsValidIndex(Machine.State) ? Definition->States[Machine.State].Name : NAME_None;
}

void UGAEGameplayAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
    LastResult = EGAEResult::Any;
    SentSequence = 0;
    ReceivedSequence = 0;
    LastAcknowledgedPrediction = 0;
    const UGAEStateMachineDefinition* Definition = ResolveStateMachineDefinition();
    if (!Definition || !Definition->States.IsValidIndex(Definition->Entry))
    {
        EndStateMachine(EGAEResult::Failed);
        return;
    }

    // Preserve the normal K2 activation hook for custom Gameplay Ability logic.
    Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
    if (!IsActive())
    {
        return;
    }

    FGAEEvent Activation;
    if (TriggerEventData)
    {
        Activation.Source = EGAEEventSource::GameplayEvent;
        Activation.Tag = TriggerEventData->EventTag;
        Activation.bHasGameplayEvent = true;
        Activation.GameplayEvent = *TriggerEventData;
    }
    Machine.Start(*this, *Definition, Activation);
}

void UGAEGameplayAbility::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
    if (bEndingStateMachine || !IsEndAbilityValid(Handle, ActorInfo))
    {
        return;
    }

    if (ScopeLockCount > 0)
    {
        WaitingToExecute.Add(FPostLockDelegate::CreateUObject(this, &ThisClass::EndAbility,
            Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled));
        return;
    }

    {
        TGuardValue<bool> EndingGuard(bEndingStateMachine, true);
        Machine.Stop(bWasCancelled ? EGAEExitReason::Cancelled : EGAEExitReason::Ended);
        if (bWasCancelled)
        {
            LastResult = EGAEResult::Failed;
        }
    }
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UGAEGameplayAbility::EndStateMachine(EGAEResult Result)
{
    LastResult = Result;
    const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
    EndAbility(GetCurrentAbilitySpecHandle(), Info, GetCurrentActivationInfo(),
        !bApplyingRemoteTransition || (Info && Info->IsNetAuthority()), false);
}

void UGAEGameplayAbility::CancelAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateCancelAbility)
{
    if (bCancellingStateMachine || bEndingStateMachine || !CanBeCanceled() || !IsEndAbilityValid(Handle, ActorInfo))
    {
        return;
    }
    if (ScopeLockCount > 0)
    {
        WaitingToExecute.Add(FPostLockDelegate::CreateUObject(this, &ThisClass::CancelAbility,
            Handle, ActorInfo, ActivationInfo, bReplicateCancelAbility));
        return;
    }

    TGuardValue<bool> CancellingGuard(bCancellingStateMachine, true);
    LastResult = EGAEResult::Failed;
    {
        TGuardValue<bool> EndingGuard(bEndingStateMachine, true);
        Machine.Stop(EGAEExitReason::Cancelled);
    }
    Super::CancelAbility(Handle, ActorInfo, ActivationInfo, bReplicateCancelAbility);
}

void UGAEGameplayAbility::PostStateMachineEvent(const FGAEEvent& Event)
{
    Machine.Post(Event);
}

void UGAEGameplayAbility::InputPressed(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
    FGameplayAbilityActivationInfo ActivationInfo)
{
    Super::InputPressed(Handle, ActorInfo, ActivationInfo);
    FGAEEvent Event;
    Event.Source = EGAEEventSource::InputPressed;
    Machine.Post(MoveTemp(Event));
}

void UGAEGameplayAbility::InputReleased(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
    FGameplayAbilityActivationInfo ActivationInfo)
{
    Super::InputReleased(Handle, ActorInfo, ActivationInfo);
    FGAEEvent Event;
    Event.Source = EGAEEventSource::InputReleased;
    Machine.Post(MoveTemp(Event));
}

bool UGAEGameplayAbility::CanEvaluateTransition(EGAETransitionNetMode Mode) const
{
    const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
    return Mode == EGAETransitionNetMode::Local || (Info &&
        (Mode == EGAETransitionNetMode::ServerAuthority ? Info->IsNetAuthority() : Info->IsLocallyControlled()));
}

void UGAEGameplayAbility::SendStateTransition(int32 TransitionIndex, int32 SourceState)
{
    const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
    const UGAEStateMachineDefinition* Definition = ResolveStateMachineDefinition();
    if (!Info || !Definition || !Definition->Transitions.IsValidIndex(TransitionIndex) ||
        (GetNetExecutionPolicy() != EGameplayAbilityNetExecutionPolicy::LocalPredicted &&
         GetNetExecutionPolicy() != EGameplayAbilityNetExecutionPolicy::ServerInitiated))
    {
        return;
    }

    const FGAETransitionDef& Transition = Definition->Transitions[TransitionIndex];
    const FPredictionKey ActivationKey = GetCurrentActivationInfo().GetActivationPredictionKey();
    if (Transition.NetMode == EGAETransitionNetMode::ClientPredicted && !Info->IsNetAuthority())
    {
        if (UAbilitySystemComponent* ASC = Info->AbilitySystemComponent.Get())
        {
            const int32 Sequence = ++SentSequence;
            OnPredictedTransitionSent(TransitionIndex, Sequence);
            ServerPredictStateTransition(TransitionIndex, SourceState, Sequence, ActivationKey, ASC->ScopedPredictionKey);
        }
    }
    else if (Transition.NetMode == EGAETransitionNetMode::ServerAuthority && !Info->IsLocallyControlled())
    {
        const int32 Target = Transition.To;
        ClientSyncStateTransition(TransitionIndex, SourceState, Target, ++SentSequence, ReceivedSequence,
            false, Definition->States[Target].ExitResult, ActivationKey);
    }
}

void UGAEGameplayAbility::ServerPredictStateTransition_Implementation(int32 TransitionIndex, int32 SourceState,
    int32 Sequence, FPredictionKey ActivationKey, FPredictionKey TransitionKey)
{
    const UGAEStateMachineDefinition* Definition = ResolveStateMachineDefinition();
    UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
    if (!IsActive() || !Definition || !ASC || Sequence <= ReceivedSequence ||
        ActivationKey != GetCurrentActivationInfo().GetActivationPredictionKey())
    {
        return;
    }
    ReceivedSequence = Sequence;
    FScopedPredictionWindow Prediction(ASC, TransitionKey);
    if (TransitionKey.IsValidKey() && !TransitionKey.IsServerInitiatedKey() &&
        Definition->Transitions.IsValidIndex(TransitionIndex) && SourceState == Machine.State)
    {
        const FGAETransitionDef& Transition = Definition->Transitions[TransitionIndex];
        const EGAEResult ExitResult = Definition->States.IsValidIndex(Transition.To)
            ? Definition->States[Transition.To].ExitResult : EGAEResult::Any;
        if (Transition.NetMode == EGAETransitionNetMode::ClientPredicted &&
            (Transition.From == SourceState || Transition.From == INDEX_NONE) &&
            Machine.ApplyRemoteTransition(Transition.To, TransitionIndex, Transition.bServerValidate, false, [this,
                TransitionIndex, SourceState, Target = Transition.To, Sequence, ExitResult, ActivationKey]()
            {
                ClientSyncStateTransition(TransitionIndex, SourceState, Target, ++SentSequence, Sequence,
                    false, ExitResult, ActivationKey);
            }))
        {
            return;
        }
    }

    ClientSyncStateTransition(INDEX_NONE, SourceState, Machine.State, ++SentSequence, Sequence, true,
        EGAEResult::Any, ActivationKey);
}

void UGAEGameplayAbility::ClientSyncStateTransition_Implementation(int32 TransitionIndex, int32 SourceState,
    int32 TargetState, int32 Sequence, int32 AcknowledgedPrediction, bool bCorrection, EGAEResult Result,
    FPredictionKey ActivationKey)
{
    if (!IsActive() || Sequence <= ReceivedSequence ||
        ActivationKey != GetCurrentActivationInfo().GetActivationPredictionKey())
    {
        return;
    }
    ReceivedSequence = Sequence;
    LastAcknowledgedPrediction = FMath::Max(LastAcknowledgedPrediction, AcknowledgedPrediction);
    const UGAEStateMachineDefinition* Definition = ResolveStateMachineDefinition();
    if (!Definition)
    {
        return;
    }

    const bool bIsPredictionAck = Definition->Transitions.IsValidIndex(TransitionIndex) &&
        Definition->Transitions[TransitionIndex].NetMode == EGAETransitionNetMode::ClientPredicted;
    TGuardValue<bool> RemoteGuard(bApplyingRemoteTransition, true);
    const bool bReenterAcknowledgedState = bIsPredictionAck && !bCorrection &&
        OnPredictedTransitionAcknowledged(TransitionIndex, AcknowledgedPrediction);
    if (bCorrection)
    {
        OnStateCorrected(AcknowledgedPrediction);
    }
    if (!IsActive())
    {
        return;
    }
    if (bReenterAcknowledgedState && TargetState == Machine.State && Result == EGAEResult::Any)
    {
        Machine.ApplyRemoteTransition(TargetState, INDEX_NONE, false, true);
        return;
    }
    if (bIsPredictionAck && !bCorrection && Machine.State == TargetState && Result != EGAEResult::Any)
    {
        EndStateMachine(Result);
        return;
    }
    if (bIsPredictionAck && !bCorrection && (LastAcknowledgedPrediction < SentSequence || Machine.State == TargetState))
    {
        return;
    }
    if (TargetState == INDEX_NONE && Result != EGAEResult::Any)
    {
        EndStateMachine(Result);
        return;
    }

    Machine.ApplyRemoteTransition(TargetState, TransitionIndex, false,
        bCorrection || Machine.State != SourceState);
}

void UGAEAbilityTask_StateMachineTick::TickTask(float DeltaTime)
{
    Super::TickTask(DeltaTime);
    if (UGAEGameplayAbility* StateAbility = Cast<UGAEGameplayAbility>(Ability))
    {
        StateAbility->Machine.Tick(DeltaTime);
    }
}
