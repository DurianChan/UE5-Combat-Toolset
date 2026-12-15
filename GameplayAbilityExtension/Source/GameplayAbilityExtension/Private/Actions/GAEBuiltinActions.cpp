#include "Actions/GAEBuiltinActions.h"

#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Ability/GAEGameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameplayMessageSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogGAEAction, Log, All);

namespace
{
bool ResolveFloat(const FGAEFloatValue& Value, const FGAEExecutionContext& Context, float& Out)
{
    double Number = 0;
    if (!Value.Resolve(Context, Number) || !FMath::IsFinite(Number) || FMath::Abs(Number) > MAX_flt)
    {
        return false;
    }
    Out = static_cast<float>(Number);
    return true;
}

FAnimMontageInstance* GetOwnedMontageInstance(const FGAEExecutionContext& Context, const UAnimMontage* Montage)
{
    if (!Montage || !Context.ASC || Context.ASC->GetAnimatingAbility() != Context.Ability ||
        Context.ASC->GetCurrentMontage() != Montage)
    {
        return nullptr;
    }
    const FGameplayAbilityActorInfo* Info = Context.GetActorInfo();
    const UAnimInstance* Anim = Info ? Info->GetAnimInstance() : nullptr;
    return Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
}
}

void UGAEAction_Wait::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    double Seconds = 0;
    if (!Duration.Resolve(Context, Seconds) || !FMath::IsFinite(Seconds) || Seconds < 0 || Seconds > MAX_flt)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    if (Seconds == 0)
    {
        FinishAction();
        return;
    }
    UAbilityTask_WaitDelay* Task = UAbilityTask_WaitDelay::WaitDelay(Context.Ability, static_cast<float>(Seconds));
    TrackTask(Task);
    Task->OnFinish.AddDynamic(this, &ThisClass::OnFinished);
    Task->ReadyForActivation();
}

void UGAEAction_Wait::OnFinished()
{
    FinishAction();
}

void UGAEAction_PlayMontage::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    float Rate = 0;
    if (!Montage || !ResolveFloat(PlayRate, Context, Rate) || Rate <= 0 ||
        (!StartSection.IsNone() && !Montage->IsValidSectionName(StartSection)) ||
        !FMath::IsFinite(StartTimeSeconds) || StartTimeSeconds < 0 ||
        (StartSection.IsNone() && StartTimeSeconds >= Montage->GetPlayLength()) ||
        !FMath::IsFinite(AnimRootMotionTranslationScale) || AnimRootMotionTranslationScale < 0)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }

    UAbilityTask_PlayMontageAndWait* Task = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
        Context.Ability, NAME_None, Montage, Rate, StartSection, true, AnimRootMotionTranslationScale,
        StartTimeSeconds, Completion == EGAEMontageCompletion::Completed || bAllowInterruptAfterBlendOut);
    TrackTask(Task);
    Task->OnCompleted.AddDynamic(this, &ThisClass::OnCompleted);
    Task->OnBlendOut.AddDynamic(this, &ThisClass::OnBlendOut);
    Task->OnCancelled.AddDynamic(this, &ThisClass::OnInterrupted);
    Task->OnInterrupted.AddDynamic(this, &ThisClass::OnInterrupted);
    Task->ReadyForActivation();
    if (IsEntered())
    {
        if (const FAnimMontageInstance* Instance = GetOwnedMontageInstance(Context, Montage))
        {
            MontageInstanceId = Instance->GetInstanceID();
        }
    }
}

void UGAEAction_PlayMontage::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    if (const FAnimMontageInstance* Instance = GetOwnedMontageInstance(Context, Montage);
        Instance && Instance->GetInstanceID() == MontageInstanceId)
    {
        // A state exit can destroy the task before the queued montage callback resets the scale.
        if (ACharacter* Character = Cast<ACharacter>(Context.Avatar);
            Character && (Character->HasAuthority() || (Character->GetLocalRole() == ROLE_AutonomousProxy &&
                Context.Ability->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::LocalPredicted)))
        {
            Character->SetAnimRootMotionTranslationScale(1.f);
        }
        Context.ASC->CurrentMontageStop();
    }
    MontageInstanceId = INDEX_NONE;
}

void UGAEAction_PlayMontage::OnCompleted()
{
    OnMontageCompleted();
}

void UGAEAction_PlayMontage::OnMontageCompleted()
{
    FinishAction();
}

void UGAEAction_PlayMontage::OnBlendOut()
{
    if (Completion == EGAEMontageCompletion::BlendOut)
    {
        FinishAction();
    }
}

void UGAEAction_PlayMontage::OnInterrupted()
{
    FinishAction(EGAEResult::Failed);
}

UGAEAction_ApplyGameplayEffectsToEventTargets::UGAEAction_ApplyGameplayEffectsToEventTargets()
{
    bRunOnClient = false;
}

void UGAEAction_ApplyGameplayEffectsToEventTargets::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    if (Timing == EGAEActionTiming::OnEnter)
    {
        Apply(Context);
    }
}

void UGAEAction_ApplyGameplayEffectsToEventTargets::OnEvent_Implementation(const FGAEExecutionContext& Context)
{
    if (Timing == EGAEActionTiming::OnEvent)
    {
        Apply(Context);
    }
}

void UGAEAction_ApplyGameplayEffectsToEventTargets::Apply(const FGAEExecutionContext& Context)
{
    const FGameplayAbilityActorInfo* Info = Context.GetActorInfo();
    float EffectLevel = 0;
    const FGameplayAbilityTargetDataHandle& Targets = Context.Event.GameplayEvent.TargetData;
    if (!Info || !Info->IsNetAuthority() || !Context.ASC || !Context.Event.bHasGameplayEvent ||
        Targets.Num() == 0 || Effects.IsEmpty() || !ResolveFloat(Level, Context, EffectLevel))
    {
        FinishAction(EGAEResult::Failed);
        return;
    }

    TMap<FGameplayTag, float> Magnitudes;
    for (const TPair<FGameplayTag, FGAEFloatValue>& Entry : SetByCaller)
    {
        float Magnitude = 0;
        if (!Entry.Key.IsValid() || !ResolveFloat(Entry.Value, Context, Magnitude))
        {
            FinishAction(EGAEResult::Failed);
            return;
        }
        Magnitudes.Add(Entry.Key, Magnitude);
    }

    TArray<FGameplayEffectSpecHandle> Specs;
    for (const TSubclassOf<UGameplayEffect>& EffectClass : Effects)
    {
        const FGameplayEffectSpecHandle Spec = EffectClass ? Context.Ability->MakeOutgoingGameplayEffectSpec(EffectClass, EffectLevel)
            : FGameplayEffectSpecHandle();
        if (!Spec.IsValid())
        {
            FinishAction(EGAEResult::Failed);
            return;
        }
        for (const TPair<FGameplayTag, float>& Magnitude : Magnitudes)
        {
            Spec.Data->SetSetByCallerMagnitude(Magnitude.Key, Magnitude.Value);
        }
        Specs.Add(Spec);
    }

    bool bApplied = false;
    for (const FGameplayEffectSpecHandle& Spec : Specs)
    {
        if (!IsEntered())
        {
            return;
        }
        const TArray<FActiveGameplayEffectHandle> Handles = Context.Ability->ApplyGameplayEffectSpecToTarget(
            Context.SpecHandle, Info, Context.Ability->GetCurrentActivationInfo(), Spec, Targets);
        bApplied |= Handles.ContainsByPredicate([](const FActiveGameplayEffectHandle& Handle)
        {
            return Handle.WasSuccessfullyApplied();
        });
    }
    FinishAction(bApplied ? EGAEResult::Succeeded : EGAEResult::Failed);
}

void UGAEAction_ControlMontage::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    if (Timing == EGAEActionTiming::OnEnter)
    {
        Execute(Context);
    }
}

void UGAEAction_ControlMontage::OnEvent_Implementation(const FGAEExecutionContext& Context)
{
    if (Timing == EGAEActionTiming::OnEvent)
    {
        Execute(Context);
    }
}

void UGAEAction_ControlMontage::Execute(const FGAEExecutionContext& Context)
{
    UAnimMontage* Montage = Context.ASC ? Context.ASC->GetCurrentMontage() : nullptr;
    if (GetOwnedMontageInstance(Context, Montage))
    {
        switch (Command)
        {
        case EGAEMontageCommand::JumpToSection:
            if (Montage->IsValidSectionName(Section))
            {
                Context.ASC->CurrentMontageJumpToSection(Section);
                FinishAction();
                return;
            }
            break;
        case EGAEMontageCommand::SetNextSection:
            if (Montage->IsValidSectionName(FromSection) && (Section.IsNone() || Montage->IsValidSectionName(Section)))
            {
                Context.ASC->CurrentMontageSetNextSectionName(FromSection, Section);
                FinishAction();
                return;
            }
            break;
        case EGAEMontageCommand::SetPlayRate:
            float Rate = 0;
            if (ResolveFloat(PlayRate, Context, Rate) && Rate > 0)
            {
                Context.ASC->CurrentMontageSetPlayRate(Rate);
                FinishAction();
                return;
            }
            break;
        }
    }
    FinishAction(EGAEResult::Failed);
}

void UGAEAction_ApplyGameplayEffect::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    double EffectLevel = 0;
    if (!Context.ASC || !Effect || !Level.Resolve(Context, EffectLevel) ||
        !FMath::IsFinite(EffectLevel) || FMath::Abs(EffectLevel) > MAX_flt)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    FActiveGameplayEffectHandle Handle;
    if (bRemoveOnExit)
    {
        Handle = ApplyEffectScoped(Effect, static_cast<float>(EffectLevel));
    }
    else
    {
        const FGameplayEffectSpecHandle Spec = Context.Ability->MakeOutgoingGameplayEffectSpec(Effect, static_cast<float>(EffectLevel));
        if (Spec.IsValid())
        {
            Handle = Context.ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data, Context.ASC->GetPredictionKeyForNewAction());
        }
    }
    FinishAction(Handle.WasSuccessfullyApplied() ? EGAEResult::Succeeded : EGAEResult::Failed);
}

void UGAEAction_AddLooseTags::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    AddTagsScoped(Tags);
    FinishAction();
}

void UGAEAction_CommitAbility::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    const bool bCommitted = Context.Ability->CommitAbility(Context.SpecHandle, Context.GetActorInfo(),
        Context.Ability->GetCurrentActivationInfo());
    FinishAction(bCommitted ? EGAEResult::Succeeded : EGAEResult::Failed);
}

void UGAEAction_SendGameplayEvent::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    double Amount = 0;
    if (!Tag.IsValid() || !Context.ASC || !Magnitude.Resolve(Context, Amount) ||
        !FMath::IsFinite(Amount) || FMath::Abs(Amount) > MAX_flt)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    FGameplayEventData Data;
    Data.EventTag = Tag;
    Data.Instigator = Context.Avatar;
    Data.Target = Context.Avatar;
    Data.EventMagnitude = static_cast<float>(Amount);
    Context.ASC->HandleGameplayEvent(Tag, &Data);
    FinishAction();
}

bool UGAEAction_BroadcastGameplayMessage::Broadcast(const FGAEExecutionContext& Context) const
{
    if (!Channel.IsValid() || !Message.IsValid() || !UGameplayMessageSubsystem::HasInstance(Context.Ability))
    {
        return false;
    }
    if (const FGAEAbilityMessage* Configured = Message.GetPtr<FGAEAbilityMessage>())
    {
        FGAEAbilityMessage Outgoing = *Configured;
        if (!Outgoing.Instigator)
        {
            Outgoing.Instigator = Context.Avatar;
        }
        UGameplayMessageSubsystem::Get(Context.Ability).BroadcastMessage(Channel, Outgoing);
    }
    else
    {
        UGameplayMessageSubsystem::Get(Context.Ability).BroadcastMessage(Channel, *Message.GetScriptStruct(), Message.GetMemory());
    }
    return true;
}

void UGAEAction_BroadcastGameplayMessage::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    if (Phase == EGAEActionPhase::OnEnter)
    {
        FinishAction(Broadcast(Context) ? EGAEResult::Succeeded : EGAEResult::Failed);
    }
    else if (Phase == EGAEActionPhase::OnExit)
    {
        FinishAction();
    }
}

void UGAEAction_BroadcastGameplayMessage::OnEvent_Implementation(const FGAEExecutionContext& Context)
{
    if (Phase == EGAEActionPhase::OnEvent)
    {
        FinishAction(Broadcast(Context) ? EGAEResult::Succeeded : EGAEResult::Failed);
    }
}

void UGAEAction_BroadcastGameplayMessage::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    if (Phase == EGAEActionPhase::OnExit)
    {
        Broadcast(Context);
    }
}

void UGAEAction_GameplayCue::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    if (!CueTag.IsValid() || !Context.ASC)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    Context.ASC->ExecuteGameplayCue(CueTag, Context.Ability->MakeEffectContext(Context.SpecHandle, Context.GetActorInfo()));
    FinishAction();
}

void UGAEAction_SpawnActor::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    Spawned.Reset();
    if (!Context.Avatar || !ActorClass)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    if (!Context.Avatar->HasAuthority() && (!bAllowClientCosmetic || ActorClass.GetDefaultObject()->GetIsReplicated()))
    {
        FinishAction();
        return;
    }

    FActorSpawnParameters Params;
    Params.Owner = Context.Avatar;
    Params.Instigator = Cast<APawn>(Context.Avatar);
    const FTransform Transform = RelativeTransform * Context.Avatar->GetActorTransform();
    AActor* Actor = Context.Avatar->GetWorld()->SpawnActor<AActor>(ActorClass, Transform, Params);
    if (!IsEntered())
    {
        if (Actor && bDestroyOnExit)
        {
            Actor->Destroy();
        }
        return;
    }
    Spawned = Actor;
    FinishAction(Actor ? EGAEResult::Succeeded : EGAEResult::Failed);
}

void UGAEAction_SpawnActor::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    if (bDestroyOnExit && Spawned.IsValid())
    {
        Spawned->Destroy();
    }
    Spawned.Reset();
}

void UGAEAction_SetVariable::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    double Number = 0;
    FinishAction(Value.Resolve(Context, Number) && WriteNumericVariable(Variable, Number)
        ? EGAEResult::Succeeded : EGAEResult::Failed);
}

void UGAEAction_DebugLog::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    UE_LOG(LogGAEAction, Log, TEXT("[%s / %s] %s"), *GetNameSafe(Context.Ability),
        *Context.Ability->GetCurrentStateName().ToString(), *Message);
    FinishAction();
}
