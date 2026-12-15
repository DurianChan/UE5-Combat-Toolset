#pragma once

#include "Core/GAEStateMachineDefinition.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "TimerManager.h"
#include "GAEStateMachineInstance.generated.h"

class UGAEAbilityTask_StateMachineTick;

USTRUCT()
struct FGAERuntimeState
{
    GENERATED_BODY()

    UPROPERTY(Transient)
    TArray<TObjectPtr<UGAEAction>> Actions;
};

USTRUCT()
struct FGAEQueuedEvent
{
    GENERATED_BODY()

    UPROPERTY(Transient)
    FGAEEvent Event;

    uint64 StateSerial = 0;
};

USTRUCT()
struct GAMEPLAYABILITYEXTENSION_API FGAEStateMachineInstance
{
    GENERATED_BODY()

    void Start(UGAEGameplayAbility& Ability, const UGAEStateMachineDefinition& InDefinition, const FGAEEvent& Activation);
    void Stop(EGAEExitReason Reason);
    void Post(FGAEEvent Event);
    void Finish(const UGAEAction& Action, EGAEResult Result);
    void Tick(float DeltaSeconds);
    bool ApplyRemoteTransition(int32 Target, int32 TransitionIndex, bool bValidate, bool bCorrection,
        TFunction<void()> BeforeEnter = {});

    int32 State = INDEX_NONE;
    int32 LastTransition = INDEX_NONE;
    double LastTransitionTime = 0;

    UPROPERTY(Transient)
    TArray<FGAEEvent> DebugEvents;

    EGAEResult GetActionResult(const FGuid& Id) const;
    bool IsActionRunning(const FGuid& Id) const;

private:
    struct FSubscriptions
    {
        TWeakObjectPtr<UAbilitySystemComponent> ASC;
        TWeakObjectPtr<UWorld> World;
        TArray<FGAEEventInterest> Interests;
        TArray<FGameplayMessageListenerHandle> Messages;
        TMap<FGameplayTag, FDelegateHandle> Tags;
        TMap<FGameplayAttribute, FDelegateHandle> Attributes;
        TArray<FTimerHandle> Timers;
        FGameplayTagContainer GameplayEventTags;
        FDelegateHandle GameplayEvents;
    };

    void Drain();
    void Dispatch(const FGAEEvent& Event);
    void CheckCompletion();
    void Enter(int32 Target, const FGAEEvent& Cause);
    void Exit(const FGAEEvent& Cause, EGAEExitReason Reason);
    bool Transition(int32 Target, int32 TransitionIndex, const FGAEEvent& Cause, bool bRemote, bool bCorrection = false,
        const TFunction<void()>& BeforeEnter = {});
    bool CanEnter(int32 Target, const FGAEExecutionContext& Context) const;
    void Queue(FGAEEvent Event, uint64 ForStateSerial);
    void QueueLifecycle(EGAEEventSource Source, int32 StateIndex, EGAEExitReason Reason);
    void RebuildActions();
    void Subscribe(bool bGlobal);
    void Unsubscribe(FSubscriptions& Subscriptions);
    void RefreshTick();
    bool ConsumeTransitionBudget();
    bool AcceptExternalEvent(EGAEEventSource Source, FGameplayTag Tag, bool bGlobal, uint64 Serial) const;
    void RecordDebugEvent(const FGAEEvent& Event);
    FGAEExecutionContext MakeContext(const FGAEEvent& Event) const;

    UPROPERTY(Transient)
    TObjectPtr<UGAEGameplayAbility> Owner = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<const UGAEStateMachineDefinition> Definition = nullptr;

    UPROPERTY(Transient)
    TArray<FGAERuntimeState> RuntimeStates;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UGAEAction>> ActiveActions;

    UPROPERTY(Transient)
    TArray<FGAEQueuedEvent> QueueItems;

    UPROPERTY(Transient)
    TObjectPtr<UGAEAbilityTask_StateMachineTick> TickTask = nullptr;

    TMap<FGuid, EGAEResult> ActionResults;
    TArray<int32> Outgoing;
    FSubscriptions GlobalSubscriptions;
    FSubscriptions StateSubscriptions;
    uint64 ActivationSerial = 0;
    uint64 StateSerial = 0;
    uint64 TransitionFrame = MAX_uint64;
    int32 TransitionsThisFrame = 0;
    int64 NextSequence = 0;
    bool bRunning = false;
    bool bProcessing = false;
    bool bCompletionQueued = false;
};
