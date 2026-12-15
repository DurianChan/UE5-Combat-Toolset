#pragma once

#include "Actions/GAEBuiltinActions.h"
#include "Combo/CTComboTypes.h"
#include "Transitions/GAETransitionTrigger.h"
#include "CTComboActions.generated.h"

class UCTGA_MeleeCombo;
class UCharacterMovementComponent;

UCLASS(meta=(DisplayName="On Combo Input Request"))
class COMBATTOOLSET_API UCTTrigger_ComboInput : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Combo", meta=(Categories="Input"))
    FGameplayTag Input;

    UPROPERTY(EditAnywhere, Category="Combo")
    ECTComboInput Type = ECTComboInput::Advance;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
    virtual bool Matches_Implementation(const FGAEExecutionContext& Context) const override;
};

UCLASS(meta=(DisplayName="Resolve Combo Edge"))
class COMBATTOOLSET_API UCTCondition_ComboEdge : public UGAECondition
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Combo", meta=(Categories="Input"))
    FGameplayTag Input;

    UPROPERTY(EditAnywhere, Category="Combo")
    ECTComboInput Type = ECTComboInput::Advance;

    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};

struct COMBATTOOLSET_API FCTComboPlayback
{
    float Base = 1.f;
    float Windup = 1.f;
    float Recovery = 1.f;
    float Begin = 0.f;
    float End = 0.f;
    float RecoverAt = MAX_flt;

    void Configure(const UAnimMontage& Clip, float Start, float Limit, float WindupScale, float RecoveryScale);
    float RateAt(float Position) const;
    float Advance(float Position, float Seconds) const;
};

UCLASS(meta=(DisplayName="Play Combo Step"))
class COMBATTOOLSET_API UCTAction_ComboStep : public UGAEAction_PlayMontage
{
    GENERATED_BODY()
public:
    UCTAction_ComboStep();
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnEvent_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnTick_Implementation(const FGAEExecutionContext& Context, float Delta) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;

    bool CanReserveAdvance(const UCTGA_MeleeCombo& Ability) const;
    bool CanReserveRestart(const UCTGA_MeleeCombo& Ability) const;
    void SubmitReservedInput(UCTGA_MeleeCombo& Ability, FGameplayTag Input, ECTComboInput Type);
    bool IsCharging() const { return bCharging; }

protected:
    virtual void OnMontageCompleted() override;

private:
    void SetCancelable(bool bCancelable);
    bool IsOpen(const UCTGA_MeleeCombo& Ability, ECTComboWindow Window) const;
    bool IsRecovery(const UCTGA_MeleeCombo& Ability) const;
    bool RequestCombo(UCTGA_MeleeCombo& Ability, FGameplayTag Input, ECTComboInput Type);
    void UpdateWindow(const FGAEExecutionContext& Context, UCTGA_MeleeCombo& Ability, ECTComboWindow Window, bool bBegin);
    void SendHitbox(const FGAEExecutionContext& Context, bool bBegin) const;
    void BlockChargeLocomotion(const FGAEExecutionContext& Context);
    void RestoreChargeLocomotion();

    FCTComboPlayback Playback;
    float AppliedRate = 1.f;
    FGameplayTag PartTag;
    TWeakObjectPtr<UCharacterMovementComponent> ChargeMovement;
    uint16 ChargeMovementSource = 0;
    int32 PlaybackId = INDEX_NONE;
    bool bCancelable = true;
    bool bImplicitRecovery = false;
    bool bHasExplicitRecovery = false;
    bool bReachedComboWindow = false;
    bool bMontageCompleted = false;
    bool bCharging = false;
    bool bReleaseLinked = false;
};
