#pragma once

#include "Core/GAECondition.h"
#include "Equipment/CTEquipmentTypes.h"
#include "CTEquipmentConditions.generated.h"

UCLASS(meta=(DisplayName="Has Pending Equipment Phase"))
class COMBATTOOLSET_API UCTCondition_HasEquipmentPhase : public UGAECondition
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Equipment")
    bool bUnequip = false;

    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};

UCLASS(meta=(DisplayName="Has Equipment Weapon"))
class COMBATTOOLSET_API UCTCondition_HasWeapon : public UGAECondition
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Equipment", meta=(Categories="Equipment.Slot"))
    FGameplayTag Slot;

    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};

UCLASS(meta=(DisplayName="Equipment State"))
class COMBATTOOLSET_API UCTCondition_EquipState : public UGAECondition
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Equipment")
    ECTEquipState State = ECTEquipState::Equipped;

    UPROPERTY(EditAnywhere, Category="Equipment", meta=(Categories="Equipment.Slot"))
    FGameplayTag Slot;

    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};
