#include "Core/GAEStateMachineInstance.h"

#include "Ability/GAEAbilityTask_StateMachineTick.h"
#include "Ability/GAEGameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "Core/GAEDeveloperSettings.h"
#include "Engine/World.h"
#include "EngineGlobals.h"
#include "GameFramework/Actor.h"
#include "NativeGameplayTags.h"

DEFINE_LOG_CATEGORY_STATIC(LogGAEStateMachine, Log, All);
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GAE_StateEntered, "GAE.StateMachine.StateEntered");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GAE_StateExited, "GAE.StateMachine.StateExited");

void FGAEStateMachineInstance::Start(UGAEGameplayAbility& Ability, const UGAEStateMachineDefinition& InDefinition,
    const FGAEEvent& Activation)
{
    if (bRunning)
    {
        Stop(EGAEExitReason::Ended);
    }

    Owner = &Ability;
    if (Definition != &InDefinition)
    {
        Definition = &InDefinition;
        RebuildActions();
    }
    NextSequence = 0;
    LastTransition = INDEX_NONE;
    LastTransitionTime = 0;
    DebugEvents.Reset();
    bRunning = true;
    ++ActivationSerial;

    {
        TGuardValue<bool> Processing(bProcessing, true);
        const bool bCanEnter = CanEnter(Definition->Entry, MakeContext(Activation));
        if (bRunning && bCanEnter)
        {
            Subscribe(true);
            if (bRunning)
            {
                Enter(Definition->Entry, Activation);
            }
        }
        else if (bRunning)
        {
            Owner->EndStateMachine(EGAEResult::Failed);
        }
    }
    Drain();
}

void FGAEStateMachineInstance::RebuildActions()
{
    RuntimeStates.Reset(Definition->States.Num());
    for (const FGAEStateDef& StateDefinition : Definition->States)
    {
        FGAERuntimeState& Runtime = RuntimeStates.AddDefaulted_GetRef();
        for (UGAEAction* Template : StateDefinition.Actions)
        {
            if (Template)
            {
                Runtime.Actions.Add(DuplicateObject<UGAEAction>(Template, Owner));
            }
        }
    }
}

FGAEExecutionContext FGAEStateMachineInstance::MakeContext(const FGAEEvent& Event) const
{
    FGAEExecutionContext Context;
    Context.Ability = Owner;
    Context.ASC = Owner->GetAbilitySystemComponentFromActorInfo();
    Context.Avatar = Owner->GetAvatarActorFromActorInfo();
    Context.SpecHandle = Owner->GetCurrentAbilitySpecHandle();
    Context.Event = Event;
    return Context;
}

void FGAEStateMachineInstance::Stop(EGAEExitReason Reason)
{
    if (!bRunning)
    {
        return;
    }

    bRunning = false;
    Exit(FGAEEvent(), Reason);
    Unsubscribe(GlobalSubscriptions);
    QueueItems.Reset();
}

void FGAEStateMachineInstance::Post(FGAEEvent Event)
{
    if (bRunning)
    {
        Queue(MoveTemp(Event), 0);
        Drain();
    }
}

void FGAEStateMachineInstance::Queue(FGAEEvent Event, uint64 ForStateSerial)
{
    Event.Sequence = ++NextSequence;
    Event.TimeSeconds = FPlatformTime::Seconds();
    QueueItems.Add({MoveTemp(Event), ForStateSerial});
}

void FGAEStateMachineInstance::Drain()
{
    if (bProcessing || !bRunning)
    {
        return;
    }
    TGuardValue<bool> Processing(bProcessing, true);
    const int32 EventLimit = FMath::Max(1, GetDefault<UGAEDeveloperSettings>()->MaxEventsPerDispatch);
    for (int32 Index = 0; bRunning && Index < QueueItems.Num(); ++Index)
    {
        if (Index >= EventLimit)
        {
            UE_LOG(LogGAEStateMachine, Warning, TEXT("%s reached the event dispatch limit (%d)."), *GetNameSafe(Owner), EventLimit);
            Owner->EndStateMachine(EGAEResult::Failed);
            break;
        }
        const FGAEQueuedEvent Item = QueueItems[Index];
        if (Item.StateSerial == 0 || Item.StateSerial == StateSerial)
        {
            Dispatch(Item.Event);
        }
    }
    QueueItems.Reset();
}

void FGAEStateMachineInstance::RecordDebugEvent(const FGAEEvent& Event)
{
    if (GetDefault<UGAEDeveloperSettings>()->bRecordDebugEvents)
    {
        constexpr int32 MaxDebugEvents = 128;
        if (DebugEvents.Num() == MaxDebugEvents)
        {
            DebugEvents.RemoveAt(0);
        }
        FGAEEvent& Recorded = DebugEvents.Add_GetRef(Event);
        Recorded.TimeSeconds = FPlatformTime::Seconds();
    }
}

void FGAEStateMachineInstance::Dispatch(const FGAEEvent& Event)
{
    if (Event.Source != EGAEEventSource::StateEntered && Event.Source != EGAEEventSource::StateExited)
    {
        RecordDebugEvent(Event);
    }
    const uint64 Serial = StateSerial;
    const FGAEExecutionContext Context = MakeContext(Event);
    const TArray<TObjectPtr<UGAEAction>> Actions = ActiveActions;
    for (UGAEAction* Action : Actions)
    {
        if (!Event.bGlobalTimer && Action->Events.ContainsByPredicate([&Event](const FGAEEventInterest& Interest) { return Interest.Matches(Event); }))
        {
            Action->OnEvent(Context);
            if (!bRunning || Serial != StateSerial)
            {
                return;
            }
        }
    }

    const TArray<int32> Candidates = Outgoing;
    for (const int32 Index : Candidates)
    {
        const FGAETransitionDef& Candidate = Definition->Transitions[Index];
        if (!Owner->CanEvaluateTransition(Candidate.NetMode) ||
            (Event.Source == EGAEEventSource::Timer && Event.bGlobalTimer != (Candidate.From == INDEX_NONE)))
        {
            continue;
        }
        bool bTriggered = Event.Source == EGAEEventSource::Tick && Candidate.bTick;
        for (const UGAETransitionTrigger* Trigger : Candidate.Triggers)
        {
            if (!bTriggered && Trigger)
            {
                bTriggered = Trigger->Matches(Context);
                if (!bRunning || Serial != StateSerial)
                {
                    return;
                }
            }
        }
        if (!bTriggered)
        {
            continue;
        }

        const bool bEligible = Candidate.Conditions.Evaluate(Context) && bRunning && CanEnter(Candidate.To, Context);
        if (!bRunning || Serial != StateSerial)
        {
            return;
        }
        if (bEligible)
        {
            Transition(Candidate.To, Index, Event, false);
            return;
        }
    }
}

bool FGAEStateMachineInstance::CanEnter(int32 Target, const FGAEExecutionContext& Context) const
{
    return Definition->States.IsValidIndex(Target) && Definition->States[Target].EnterConditions.Evaluate(Context);
}

bool FGAEStateMachineInstance::ConsumeTransitionBudget()
{
    if (TransitionFrame != GFrameCounter)
    {
        TransitionFrame = GFrameCounter;
        TransitionsThisFrame = 0;
    }
    const int32 Limit = FMath::Max(1, GetDefault<UGAEDeveloperSettings>()->MaxTransitionsPerFrame);
    if (++TransitionsThisFrame <= Limit)
    {
        return true;
    }

    UE_LOG(LogGAEStateMachine, Warning, TEXT("%s reached the transition limit (%d) in one frame."),
        *GetNameSafe(Owner), Limit);
    Owner->EndStateMachine(EGAEResult::Failed);
    return false;
}

bool FGAEStateMachineInstance::Transition(int32 Target, int32 TransitionIndex, const FGAEEvent& Cause,
    bool bRemote, bool bCorrection, const TFunction<void()>& BeforeEnter)
{
    if (!ConsumeTransitionBudget())
    {
        return false;
    }

    const int32 Previous = State;
    UAbilitySystemComponent* ASC = Owner->GetAbilitySystemComponentFromActorInfo();
    const bool bPredict = !bRemote && Definition->Transitions.IsValidIndex(TransitionIndex) &&
        Definition->Transitions[TransitionIndex].NetMode == EGAETransitionNetMode::ClientPredicted &&
        !Owner->GetCurrentActorInfo()->IsNetAuthority() && ASC;
    TOptional<FScopedPredictionWindow> Prediction;
    if (bPredict)
    {
        Prediction.Emplace(ASC, true);
        if (!ASC->ScopedPredictionKey.IsValidForMorePrediction())
        {
            return false;
        }
    }

    Exit(Cause, bCorrection ? EGAEExitReason::Correction : EGAEExitReason::Transition);
    if (!bRunning)
    {
        return false;
    }
    LastTransition = TransitionIndex;
    LastTransitionTime = FPlatformTime::Seconds();
    FGAEEvent Jump;
    Jump.Source = EGAEEventSource::Transition;
    Jump.StateIndex = Target;
    Jump.TransitionIndex = TransitionIndex;
    Jump.Sequence = Cause.Sequence;
    Jump.TimeSeconds = LastTransitionTime;
    Jump.ExitReason = bCorrection ? EGAEExitReason::Correction : EGAEExitReason::Transition;
    RecordDebugEvent(Jump);
    if (!bRemote)
    {
        Owner->SendStateTransition(TransitionIndex, Previous);
    }
    else if (BeforeEnter)
    {
        BeforeEnter();
    }

    if (bPredict && Definition->States[Target].ExitResult != EGAEResult::Any)
    {
        // Keep the client ability active until the server accepts the exit or corrects it.
        State = Target;
        QueueLifecycle(EGAEEventSource::StateEntered, Target, EGAEExitReason::Transition);
    }
    else
    {
        Enter(Target, Cause);
    }
    return true;
}

bool FGAEStateMachineInstance::ApplyRemoteTransition(int32 Target, int32 TransitionIndex, bool bValidate, bool bCorrection,
    TFunction<void()> BeforeEnter)
{
    if (!bRunning || bProcessing || !Definition->States.IsValidIndex(Target))
    {
        return false;
    }
    bool bApplied = false;
    {
        TGuardValue<bool> Processing(bProcessing, true);
        FGAEEvent Cause;
        Cause.StateIndex = State;
        const FGAEExecutionContext Context = MakeContext(Cause);
        const bool bValidated = !bValidate || (Definition->Transitions.IsValidIndex(TransitionIndex) &&
            Definition->Transitions[TransitionIndex].Conditions.Evaluate(Context) && bRunning && CanEnter(Target, Context));
        if (bRunning && bValidated)
        {
            bApplied = Transition(Target, TransitionIndex, Cause, true, bCorrection, BeforeEnter);
        }
    }
    Drain();
    return bApplied;
}

void FGAEStateMachineInstance::Enter(int32 Target, const FGAEEvent& Cause)
{
    State = Target;
    const uint64 Serial = ++StateSerial;
    bCompletionQueued = false;
    ActionResults.Reset();
    const FGAEStateDef& StateDefinition = Definition->States[State];
    if (StateDefinition.ExitResult != EGAEResult::Any)
    {
        QueueLifecycle(EGAEEventSource::StateEntered, State, EGAEExitReason::Transition);
        Owner->EndStateMachine(StateDefinition.ExitResult);
        return;
    }

    Definition->GetOutgoing(State, Outgoing);
    const FGAEExecutionContext Context = MakeContext(Cause);
    TArray<TObjectPtr<UGAEAction>> Enabled;
    for (UGAEAction* Action : RuntimeStates[State].Actions)
    {
        if (Action->CanRun(Context))
        {
            Enabled.Add(Action);
        }
        if (!bRunning || StateSerial != Serial)
        {
            return;
        }
    }

    ActiveActions = Enabled;
    Subscribe(false);
    if (!bRunning || StateSerial != Serial)
    {
        return;
    }
    RefreshTick();
    for (UGAEAction* Action : Enabled)
    {
        Action->Enter(Context);
        if (!bRunning || StateSerial != Serial)
        {
            return;
        }
    }
    QueueLifecycle(EGAEEventSource::StateEntered, State, EGAEExitReason::Transition);
    CheckCompletion();
}

void FGAEStateMachineInstance::Exit(const FGAEEvent& Cause, EGAEExitReason Reason)
{
    const int32 Previous = State;
    if (Previous == INDEX_NONE)
    {
        return;
    }

    State = INDEX_NONE;
    const uint64 Serial = ++StateSerial;
    const FGAEExecutionContext Context = MakeContext(Cause);
    const TArray<TObjectPtr<UGAEAction>> Leaving = MoveTemp(ActiveActions);
    for (int32 Index = Leaving.Num() - 1; Index >= 0; --Index)
    {
        Leaving[Index]->Exit(Context, Reason);
    }

    if (Serial == StateSerial)
    {
        Unsubscribe(StateSubscriptions);
        Outgoing.Reset();
        if (TickTask)
        {
            TickTask->EndTask();
            TickTask = nullptr;
        }
        QueueLifecycle(EGAEEventSource::StateExited, Previous, Reason);
    }
}

void FGAEStateMachineInstance::QueueLifecycle(EGAEEventSource Source, int32 StateIndex, EGAEExitReason Reason)
{
    const bool bEntering = Source == EGAEEventSource::StateEntered;
    const FGameplayTag Channel = bEntering ? TAG_GAE_StateEntered : TAG_GAE_StateExited;
    FGAEEvent Event;
    Event.Source = Source;
    Event.Tag = Channel;
    Event.StateIndex = StateIndex;
    Event.ExitReason = Reason;
    RecordDebugEvent(Event);
    if (bRunning)
    {
        Queue(Event, bEntering ? StateSerial : 0);
    }
    if (Owner->bBroadcastLifecycleMessages && UGameplayMessageSubsystem::HasInstance(Owner))
    {
        FGAEAbilityMessage Message;
        Message.Instigator = Owner->GetAvatarActorFromActorInfo();
        Message.Target = Message.Instigator;
        Message.Payload.InitializeAs<FGAEEvent>(Event);
        UGameplayMessageSubsystem::Get(Owner).BroadcastMessage(Channel, Message);
    }
}

void FGAEStateMachineInstance::Finish(const UGAEAction& Action, EGAEResult Result)
{
    if (!bRunning || !ActiveActions.Contains(&Action) || ActionResults.Contains(Action.Id))
    {
        return;
    }

    ActionResults.Add(Action.Id, Result);
    FGAEEvent Event;
    Event.Source = EGAEEventSource::ActionFinished;
    Event.ActionId = Action.Id;
    Event.Result = Result;
    Event.StateIndex = State;
    Queue(MoveTemp(Event), StateSerial);
    CheckCompletion();
    Drain();
}

EGAEResult FGAEStateMachineInstance::GetActionResult(const FGuid& Id) const
{
    const EGAEResult* Result = ActionResults.Find(Id);
    return Result ? *Result : EGAEResult::Any;
}

bool FGAEStateMachineInstance::IsActionRunning(const FGuid& Id) const
{
    return bRunning && !ActionResults.Contains(Id) && ActiveActions.ContainsByPredicate([&Id](const UGAEAction* Action)
    {
        return Action->Id == Id;
    });
}

void FGAEStateMachineInstance::CheckCompletion()
{
    if (bCompletionQueued || State == INDEX_NONE)
    {
        return;
    }

    const EGAECompletionPolicy Policy = Definition->States[State].Completion;
    if (Policy == EGAECompletionPolicy::Never || (Policy == EGAECompletionPolicy::Any && ActionResults.IsEmpty()) ||
        (Policy == EGAECompletionPolicy::All && ActionResults.Num() != ActiveActions.Num()))
    {
        return;
    }

    bCompletionQueued = true;
    FGAEEvent Event;
    Event.Source = EGAEEventSource::StateCompleted;
    Event.StateIndex = State;
    Event.Result = EGAEResult::Succeeded;
    for (const TPair<FGuid, EGAEResult>& Result : ActionResults)
    {
        if (Result.Value == EGAEResult::Failed)
        {
            Event.Result = EGAEResult::Failed;
            break;
        }
    }
    Queue(MoveTemp(Event), StateSerial);
}

void FGAEStateMachineInstance::RefreshTick()
{
    const bool bNeedsTick = ActiveActions.ContainsByPredicate([](const UGAEAction* Action) { return Action->bTick; }) ||
        Outgoing.ContainsByPredicate([this](int32 Index)
        {
            const FGAETransitionDef& Transition = Definition->Transitions[Index];
            return Transition.bTick && Owner->CanEvaluateTransition(Transition.NetMode);
        });
    if (bNeedsTick && !TickTask)
    {
        TickTask = UAbilityTask::NewAbilityTask<UGAEAbilityTask_StateMachineTick>(Owner);
        TickTask->ReadyForActivation();
    }
}

void FGAEStateMachineInstance::Tick(float DeltaSeconds)
{
    if (!bRunning || bProcessing || State == INDEX_NONE)
    {
        return;
    }

    {
        TGuardValue<bool> Processing(bProcessing, true);
        FGAEEvent Event;
        Event.Source = EGAEEventSource::Tick;
        Event.StateIndex = State;
        const uint64 Serial = StateSerial;
        const FGAEExecutionContext Context = MakeContext(Event);
        const TArray<TObjectPtr<UGAEAction>> Actions = ActiveActions;
        for (UGAEAction* Action : Actions)
        {
            if (Action->bTick)
            {
                Action->OnTick(Context, DeltaSeconds);
                if (!bRunning || Serial != StateSerial)
                {
                    return;
                }
            }
        }
        Queue(MoveTemp(Event), Serial);
    }
    Drain();
}

void FGAEStateMachineInstance::Subscribe(bool bGlobal)
{
    FSubscriptions& Bindings = bGlobal ? GlobalSubscriptions : StateSubscriptions;
    if (!bGlobal)
    {
        for (const UGAEAction* Action : ActiveActions)
        {
            Bindings.Interests.Append(Action->Events);
        }
    }

    const TArray<int32>& Transitions = bGlobal ? Definition->AnyStateTransitions : Outgoing;
    for (int32 Index : Transitions)
    {
        const FGAETransitionDef& Transition = Definition->Transitions[Index];
        if ((!bGlobal && Transition.From == INDEX_NONE) || !Owner->CanEvaluateTransition(Transition.NetMode))
        {
            continue;
        }
        for (const UGAETransitionTrigger* Trigger : Transition.Triggers)
        {
            if (Trigger)
            {
                const TArray<FGAEEventInterest> Declared = Trigger->GetInterests();
                if (!bRunning)
                {
                    return;
                }
                Bindings.Interests.Append(Declared);
            }
        }
    }

    TMap<FGameplayTag, bool> MessageChannels;
    TSet<FGameplayTag> TagChanges;
    TSet<FGameplayAttribute> AttributeChanges;
    TArray<float> Delays;
    bool bAnyGameplayEvent = false;
    bool bGameplayEvents = false;
    for (const FGAEEventInterest& Interest : Bindings.Interests)
    {
        switch (Interest.Source)
        {
        case EGAEEventSource::GameplayEvent:
            bGameplayEvents = true;
            bAnyGameplayEvent |= !Interest.Tag.IsValid();
            if (Interest.Tag.IsValid())
            {
                Bindings.GameplayEventTags.AddTag(Interest.Tag);
            }
            break;
        case EGAEEventSource::GameplayMessage:
            if (Interest.Tag.IsValid())
            {
                MessageChannels.FindOrAdd(Interest.Tag) |= Interest.bMatchChildren;
            }
            break;
        case EGAEEventSource::TagAdded:
        case EGAEEventSource::TagRemoved:
            if (Interest.Tag.IsValid())
            {
                TagChanges.Add(Interest.Tag);
            }
            break;
        case EGAEEventSource::Timer:
            if (FMath::IsFinite(Interest.Seconds) && Interest.Seconds >= 0)
            {
                Delays.AddUnique(Interest.Seconds);
            }
            break;
        case EGAEEventSource::AttributeChanged:
            if (Interest.Attribute.IsValid())
            {
                AttributeChanges.Add(Interest.Attribute);
            }
            break;
        default:
            break;
        }
    }

    const uint64 Serial = bGlobal ? ActivationSerial : StateSerial;
    Bindings.ASC = Owner->GetAbilitySystemComponentFromActorInfo();
    Bindings.World = Owner->GetWorld();
    if (UAbilitySystemComponent* ASC = Bindings.ASC.Get())
    {
        if (bGameplayEvents)
        {
            if (bAnyGameplayEvent)
            {
                Bindings.GameplayEventTags.Reset();
            }
            Bindings.GameplayEvents = ASC->AddGameplayEventTagContainerDelegate(Bindings.GameplayEventTags,
                FGameplayEventTagMulticastDelegate::FDelegate::CreateWeakLambda(Owner.Get(),
                    [this, Serial, bGlobal](FGameplayTag Tag, const FGameplayEventData* Data)
                    {
                        if (!AcceptExternalEvent(EGAEEventSource::GameplayEvent, Tag, bGlobal, Serial))
                        {
                            return;
                        }
                        FGAEEvent Event;
                        Event.Source = EGAEEventSource::GameplayEvent;
                        Event.Tag = Tag;
                        if (Data)
                        {
                            Event.bHasGameplayEvent = true;
                            Event.GameplayEvent = *Data;
                        }
                        Post(MoveTemp(Event));
                    }));
        }
        for (const FGameplayTag& Tag : TagChanges)
        {
            Bindings.Tags.Add(Tag, ASC->RegisterGameplayTagEvent(Tag).AddWeakLambda(Owner.Get(),
                [this, Serial, bGlobal](FGameplayTag ChangedTag, int32 Count)
                {
                    const EGAEEventSource Source = Count > 0 ? EGAEEventSource::TagAdded : EGAEEventSource::TagRemoved;
                    if (AcceptExternalEvent(Source, ChangedTag, bGlobal, Serial))
                    {
                        FGAEEvent Event;
                        Event.Source = Source;
                        Event.Tag = ChangedTag;
                        Post(MoveTemp(Event));
                    }
                }));
        }
        for (const FGameplayAttribute& Attribute : AttributeChanges)
        {
            // A global subscription already feeds both global and state consumers.
            if (!bGlobal && GlobalSubscriptions.Attributes.Contains(Attribute))
            {
                continue;
            }
            Bindings.Attributes.Add(Attribute, ASC->GetGameplayAttributeValueChangeDelegate(Attribute).AddWeakLambda(Owner.Get(),
                [this, Serial, bGlobal](const FOnAttributeChangeData& Change)
                {
                    if (!bRunning || Serial != (bGlobal ? ActivationSerial : StateSerial) || Change.OldValue == Change.NewValue)
                    {
                        return;
                    }
                    FGAEEvent Event;
                    Event.Source = EGAEEventSource::AttributeChanged;
                    FGAEAttributeChangedPayload& Payload = Event.Payload.InitializeAs<FGAEAttributeChangedPayload>();
                    Payload.Attribute = Change.Attribute;
                    Payload.OldValue = Change.OldValue;
                    Payload.NewValue = Change.NewValue;
                    Queue(MoveTemp(Event), bGlobal ? 0 : Serial);
                    Drain();
                }));
        }
    }

    if (!MessageChannels.IsEmpty() && UGameplayMessageSubsystem::HasInstance(Owner))
    {
        UGameplayMessageSubsystem& Router = UGameplayMessageSubsystem::Get(Owner);
        for (const TPair<FGameplayTag, bool>& Channel : MessageChannels)
        {
            bool bCovered = false;
            for (FGameplayTag Parent = Channel.Key.RequestDirectParent(); Parent.IsValid(); Parent = Parent.RequestDirectParent())
            {
                if (const bool* bPartial = MessageChannels.Find(Parent); bPartial && *bPartial)
                {
                    bCovered = true;
                    break;
                }
            }
            if (!bCovered)
            {
                Bindings.Messages.Add(Router.RegisterListener(Channel.Key,
                    [this, WeakOwner = TWeakObjectPtr<UGAEGameplayAbility>(Owner), Serial, bGlobal](
                        FGameplayTag Tag, const UScriptStruct* Type, const void* Bytes)
                    {
                        if (WeakOwner.IsValid() && Type && Bytes &&
                            AcceptExternalEvent(EGAEEventSource::GameplayMessage, Tag, bGlobal, Serial))
                        {
                            FGAEEvent Event;
                            Event.Source = EGAEEventSource::GameplayMessage;
                            Event.Tag = Tag;
                            Event.Payload.InitializeAs(Type, static_cast<const uint8*>(Bytes));
                            Post(MoveTemp(Event));
                        }
                    },
                    nullptr, Channel.Value ? EGameplayMessageMatch::PartialMatch : EGameplayMessageMatch::ExactMatch));
            }
        }
    }

    for (const float Delay : Delays)
    {
        const auto Timer = FTimerDelegate::CreateWeakLambda(Owner.Get(), [this, Serial, Delay, bGlobal]()
        {
            if (bRunning && Serial == (bGlobal ? ActivationSerial : StateSerial))
            {
                FGAEEvent Event;
                Event.Source = EGAEEventSource::Timer;
                Event.Seconds = Delay;
                Event.bGlobalTimer = bGlobal;
                Queue(MoveTemp(Event), bGlobal ? 0 : Serial);
                Drain();
            }
        });
        if (Delay == 0)
        {
            Timer.ExecuteIfBound();
        }
        else if (UWorld* World = Bindings.World.Get())
        {
            World->GetTimerManager().SetTimer(Bindings.Timers.AddDefaulted_GetRef(), Timer, Delay, false);
        }
    }
}

bool FGAEStateMachineInstance::AcceptExternalEvent(EGAEEventSource Source, FGameplayTag Tag, bool bGlobal, uint64 Serial) const
{
    if (!bRunning || Serial != (bGlobal ? ActivationSerial : StateSerial))
    {
        return false;
    }

    FGAEEvent Event;
    Event.Source = Source;
    Event.Tag = Tag;
    const auto Matches = [&Event](const FGAEEventInterest& Interest)
    {
        if (Event.Source == EGAEEventSource::TagAdded || Event.Source == EGAEEventSource::TagRemoved)
        {
            return Interest.Source == Event.Source && Interest.Tag == Event.Tag;
        }
        if (Event.Source == EGAEEventSource::GameplayMessage && !Interest.Tag.IsValid())
        {
            return false;
        }
        return Interest.Matches(Event);
    };
    const bool bGlobalMatch = GlobalSubscriptions.Interests.ContainsByPredicate(Matches);
    return bGlobal ? bGlobalMatch : !bGlobalMatch && StateSubscriptions.Interests.ContainsByPredicate(Matches);
}

void FGAEStateMachineInstance::Unsubscribe(FSubscriptions& Bindings)
{
    if (UAbilitySystemComponent* ASC = Bindings.ASC.Get())
    {
        if (Bindings.GameplayEvents.IsValid())
        {
            ASC->RemoveGameplayEventTagContainerDelegate(Bindings.GameplayEventTags, Bindings.GameplayEvents);
        }
        for (const TPair<FGameplayTag, FDelegateHandle>& Tag : Bindings.Tags)
        {
            ASC->UnregisterGameplayTagEvent(Tag.Value, Tag.Key);
        }
        for (const TPair<FGameplayAttribute, FDelegateHandle>& Attribute : Bindings.Attributes)
        {
            ASC->GetGameplayAttributeValueChangeDelegate(Attribute.Key).Remove(Attribute.Value);
        }
    }
    for (FGameplayMessageListenerHandle& Handle : Bindings.Messages)
    {
        Handle.Unregister();
    }
    if (UWorld* World = Bindings.World.Get())
    {
        for (FTimerHandle& Timer : Bindings.Timers)
        {
            World->GetTimerManager().ClearTimer(Timer);
        }
    }
    Bindings = {};
}
