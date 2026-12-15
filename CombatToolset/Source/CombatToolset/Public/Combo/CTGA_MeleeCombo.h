#pragma once

#include "Ability/GAEGameplayAbility.h"
#include "Combo/CTComboTypes.h"
#include "Hitbox/CTHitPayloadProvider.h"
#include "CTGA_MeleeCombo.generated.h"

class UCTCondition_ComboEdge;
class UCTAction_ComboStep;

UCLASS(Abstract, Blueprintable)
class COMBATTOOLSET_API UCTGA_MeleeCombo : public UGAEGameplayAbility, public ICTHitPayloadProvider
{
    GENERATED_BODY()

public:
    UCTGA_MeleeCombo();

    UFUNCTION(BlueprintPure, Category="Combo")
    FName GetCurrentComboRow() const { return CurrentRow; }

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Combo")
    TSubclassOf<UGameplayEffect> DefaultDamageEffect;

    virtual bool AcceptsInputTag(FGameplayTag InputTag) const override;
    virtual bool CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
        FGameplayTagContainer* OptionalRelevantTags) const override;
    virtual bool ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* Info,
        const FGameplayEventData* Payload) const override;
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData) override;
    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

    FName ResolveComboInput(FGameplayTag Input, ECTComboInput Type) const;
    const FCTAttackRow* GetAttackRow() const;
    static UDataTable* FindLoadedTable(AActor* Avatar);
    bool CanReserveComboInput(FGameplayTag ChargedInput, ECTComboInput& Type) const;
    uint32 GetComboStepSerial() const { return ComboStepSerial; }
    void ReserveComboInput(FGameplayTag ChargedInput, ECTComboInput Type, float Seconds);
    void SubmitReservedComboInput(uint32 Step, FGameplayTag Input, ECTComboInput Type);
    void CancelChargeInput(FGameplayTag ChargedInput);
    virtual bool MakeHitData(const FGameplayAbilityActorInfo& Info, int32 HitIndex, FCTHitData& Out) const override;
    virtual bool MakeHitPayload(const FGameplayAbilityActorInfo& Info, int32 HitIndex, FCTHitPayload& Out) const override;

protected:
    virtual void OnPredictedTransitionSent(int32 TransitionIndex, int32 Sequence) override;
    virtual bool OnPredictedTransitionAcknowledged(int32 TransitionIndex, int32 Sequence) override;
    virtual void OnStateCorrected(int32 AcknowledgedSequence) override;

private:
    friend class UCTAction_ComboStep;
    friend class UCTCondition_ComboEdge;

    struct FComboTransition
    {
        FGameplayTag Input;
        ECTComboInput Type = ECTComboInput::Advance;
    };
    struct FRowPrediction
    {
        FName Before;
        FName After;
        FGameplayTagContainer Tags;
        double SentAt = 0;
        FPredictionKey StepKey;
    };

    bool IsAttackInput(FGameplayTag Tag) const;
    const UCTCondition_ComboEdge* FindComboEdge(int32 TransitionIndex) const;
    bool EnterAttack(const FGAEExecutionContext& Context);
    bool StageTransition(FGameplayTag Input, ECTComboInput Type);
    FGameplayTagContainer GetComboTags() const;
    FName ResolveFrom(FName From, const FComboTransition& Transition, const FGameplayTagContainer& Tags) const;
    void FailCorrection();
    void FinishCharging(bool bCancel);

    UFUNCTION(Server, Reliable)
    void ServerReserveComboInput(FPredictionKey ActivationKey, FPredictionKey StepKey, FName Row,
        FGameplayTag ChargedInput, ECTComboInput Type, float Seconds);
    UFUNCTION(Server, Reliable)
    void ServerFinishCharge(FPredictionKey ActivationKey, FPredictionKey StepKey, FName Row, bool bCancel);

    UPROPERTY(Transient)
    TObjectPtr<UDataTable> ComboTable;

    FName CurrentRow;
    FName ConfirmedRow;
    FName StagedRow;
    FGameplayTagContainer TransitionTags;
    double ConfirmedAt = 0;
    double RestoreAt = 0;
    bool bRestoreRow = false;
    bool bResolvingAfterCorrection = false;
    FGameplayTag BufferedInput;
    TArray<int32, TFixedAllocator<static_cast<int32>(ECTComboWindow::Count)>> OpenWindows;
    TMap<int32, FRowPrediction> RowHistory;
    TWeakObjectPtr<UCTAction_ComboStep> ActiveStep;
    FPredictionKey ActiveStepKey;
    FPredictionKey ConfirmedStepKey;
    uint32 ComboStepSerial = 0;
    double InputReservedUntil = 0;
    bool bChargeReleased = false;
};
