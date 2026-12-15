#pragma once

#include "Abilities/GameplayAbility.h"
#include "Core/GAEStateMachineInstance.h"
#include "GAEGameplayAbility.generated.h"

UCLASS(Blueprintable)
class GAMEPLAYABILITYEXTENSION_API UGAEGameplayAbility : public UGameplayAbility
{
    GENERATED_BODY()
public:
    UGAEGameplayAbility();

    UFUNCTION(BlueprintCallable, Category="State Machine")
    void PostStateMachineEvent(const FGAEEvent& Event);

    UFUNCTION(BlueprintPure, Category="State Machine")
    int32 GetCurrentStateIndex() const { return Machine.State; }

    UFUNCTION(BlueprintPure, Category="State Machine")
    FName GetCurrentStateName() const;

    UFUNCTION(BlueprintPure, Category="State Machine")
    EGAEResult GetLastStateMachineResult() const { return LastResult; }

    const FGAEStateMachineInstance& GetStateMachineInstance() const { return Machine; }
    const UGAEStateMachineDefinition* GetStateMachineDefinition() const;

    virtual bool AcceptsInputTag(FGameplayTag InputTag) const { return false; }
    bool HasGameplayEventTrigger(FGameplayTag Tag) const;

    UPROPERTY(EditDefaultsOnly, Category="State Machine")
    bool bBroadcastLifecycleMessages = false;

#if WITH_EDITOR
    void SetCompiledStateMachine(UGAEStateMachineDefinition* Definition)
    {
        CompiledStateMachine = Definition;
        bInheritCompiledStateMachine = false;
    }
    void InheritCompiledStateMachine()
    {
        CompiledStateMachine = nullptr;
        bInheritCompiledStateMachine = true;
    }
#endif

    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
    virtual void CancelAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateCancelAbility) override;
    virtual void InputPressed(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        FGameplayAbilityActivationInfo ActivationInfo) override;
    virtual void InputReleased(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        FGameplayAbilityActivationInfo ActivationInfo) override;

protected:
    // The compiler owns this definition on the class default object.
    UPROPERTY()
    TObjectPtr<UGAEStateMachineDefinition> CompiledStateMachine;

    virtual const UGAEStateMachineDefinition* ResolveStateMachineDefinition() const;
    // Sent after exiting the source state and before entering the predicted target.
    virtual void OnPredictedTransitionSent(int32 TransitionIndex, int32 Sequence) {}
    // Return true to re-enter the acknowledged state after an earlier correction changed its local data.
    virtual bool OnPredictedTransitionAcknowledged(int32 TransitionIndex, int32 Sequence) { return false; }
    // Called before re-entering the authoritative state.
    virtual void OnStateCorrected(int32 AcknowledgedSequence) {}

private:
    friend struct FGAEStateMachineInstance;
    friend class UGAEAbilityTask_StateMachineTick;
    friend class UGAEAction;
    friend class UGAEAction_ApplyGameplayEffectsToEventTargets;

    void EndStateMachine(EGAEResult Result);
    void SendStateTransition(int32 TransitionIndex, int32 SourceState);
    bool CanEvaluateTransition(EGAETransitionNetMode Mode) const;

    UFUNCTION(Server, Reliable)
    void ServerPredictStateTransition(int32 TransitionIndex, int32 SourceState, int32 Sequence,
        FPredictionKey ActivationKey, FPredictionKey TransitionKey);

    UFUNCTION(Client, Reliable)
    void ClientSyncStateTransition(int32 TransitionIndex, int32 SourceState, int32 TargetState, int32 Sequence,
        int32 AcknowledgedPrediction, bool bCorrection, EGAEResult Result, FPredictionKey ActivationKey);

    UPROPERTY(Transient)
    FGAEStateMachineInstance Machine;

    UPROPERTY()
    bool bInheritCompiledStateMachine = false;

    EGAEResult LastResult = EGAEResult::Any;
    int32 SentSequence = 0;
    int32 ReceivedSequence = 0;
    int32 LastAcknowledgedPrediction = 0;
    bool bEndingStateMachine = false;
    bool bCancellingStateMachine = false;
    bool bApplyingRemoteTransition = false;
};
