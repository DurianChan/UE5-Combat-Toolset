#pragma once

#include "Actions/GAEBuiltinActions.h"
#include "Equipment/CTEquipmentTypes.h"
#include "CTEquipmentActions.generated.h"

UCLASS(meta=(DisplayName="Play Equipment Montage"))
class COMBATTOOLSET_API UCTAction_PlayEquipmentMontage : public UGAEAction_PlayMontage
{
    GENERATED_BODY()

public:
    UCTAction_PlayEquipmentMontage();

    UPROPERTY(EditAnywhere, Category="Equipment")
    bool bUnequip = false;

    UPROPERTY(EditAnywhere, Category="Equipment", meta=(Categories="Equipment.Slot"))
    FGameplayTag Slot;

    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnTick_Implementation(const FGAEExecutionContext& Context, float DeltaSeconds) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;

private:
    FGameplayTag PlaybackSlot;
    int32 InstanceId = INDEX_NONE;
    bool bStarted = false;
    TOptional<EGAEMontageCompletion> PreviousCompletion;
};

UCLASS(meta=(DisplayName="Set Equipment State"))
class COMBATTOOLSET_API UCTAction_SetEquipState : public UGAEAction
{
    GENERATED_BODY()

public:
    UCTAction_SetEquipState();

    UPROPERTY(EditAnywhere, Category="Equipment")
    ECTEquipState State = ECTEquipState::Equipping;

    UPROPERTY(EditAnywhere, Category="Equipment")
    bool bSetStateOnEnter = true;

    UPROPERTY(EditAnywhere, Category="Equipment")
    bool bCommitOnAttach = false;

    UPROPERTY(EditAnywhere, Category="Equipment")
    ECTEquipState AttachedState = ECTEquipState::Equipped;

    UPROPERTY(EditAnywhere, Category="Equipment")
    bool bRollbackOnExit = false;

    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnEvent_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;
};

UCLASS(meta=(DisplayName="Switch Weapon"))
class COMBATTOOLSET_API UCTAction_SwitchWeapon : public UGAEAction
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Equipment", meta=(Categories="Equipment.Slot"))
    FGameplayTag Slot;

    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};
