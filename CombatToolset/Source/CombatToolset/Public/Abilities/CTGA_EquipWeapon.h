#pragma once

#include "Ability/GAEGameplayAbility.h"
#include "CTGA_EquipWeapon.generated.h"

class UCTEquipmentComponent;

// Grant once with the avatar's permanent abilities. Equipment row grants are temporary.
UCLASS(Abstract, Blueprintable, meta=(DisplayName="GA Equip Weapon"))
class COMBATTOOLSET_API UCTGA_EquipWeapon : public UGAEGameplayAbility
{
    GENERATED_BODY()

public:
    UCTGA_EquipWeapon();

    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData) override;

    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

    FGameplayTag GetPhaseSlot(bool bUnequip) const { return bUnequip ? UnequipSlot : EquipSlot; }
    bool IsPhaseValid(const UCTEquipmentComponent& Equipment, bool bUnequip) const;

private:
    FGameplayTag UnequipSlot;
    FGameplayTag EquipSlot;
    int32 UnequipInstance = INDEX_NONE;
    int32 EquipInstance = INDEX_NONE;
    bool bRunningEquipment = false;
};
