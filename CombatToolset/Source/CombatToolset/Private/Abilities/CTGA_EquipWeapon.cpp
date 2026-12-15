#include "Abilities/CTGA_EquipWeapon.h"

#include "CTGameplayTags.h"
#include "Equipment/CTEquipmentComponent.h"

UCTGA_EquipWeapon::UCTGA_EquipWeapon()
{
    SetAssetTags(FGameplayTagContainer(CTGameplayTags::AbilityEquip));
    ActivationBlockedTags.AddTag(CTGameplayTags::Dead);
    ActivationBlockedTags.AddTag(CTGameplayTags::Counter);
    bServerRespectsRemoteAbilityCancellation = false;
    for (const FGameplayTag Tag : {CTGameplayTags::EventRequestSlot.GetTag(), CTGameplayTags::EventCycle.GetTag()})
    {
        FAbilityTriggerData& Trigger = AbilityTriggers.AddDefaulted_GetRef();
        Trigger.TriggerTag = Tag;
        Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
    }
}

void UCTGA_EquipWeapon::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData)
{
    UCTEquipmentComponent* Equipment = Info ? UCTEquipmentComponent::FindEquipment(Info->AvatarActor.Get()) : nullptr;
    const FGameplayTag Target = Equipment ? Equipment->ResolveRequestedSlot(TriggerData) : FGameplayTag();
    const FCTEquipmentEntry* Requested = Equipment ? Equipment->FindEntry(Target) : nullptr;
    if (!Requested)
    {
        EndAbility(Handle, Info, ActivationInfo, true, true);
        return;
    }

    const bool bNeedsUnequip = Equipment->GetEquipState() == ECTEquipState::Equipped;
    UnequipSlot = bNeedsUnequip ? Equipment->GetActiveSlot() : FGameplayTag();
    const FCTEquipmentEntry* Unequipping = Equipment->FindEntry(UnequipSlot);
    UnequipInstance = Unequipping ? Unequipping->InstanceId : INDEX_NONE;
    if (Target == UnequipSlot && TriggerData->EventTag == CTGameplayTags::EventCycle)
    {
        EndAbility(Handle, Info, ActivationInfo, true, false);
        return;
    }
    EquipSlot = Target == UnequipSlot ? FGameplayTag() : Target;
    EquipInstance = EquipSlot.IsValid() ? Requested->InstanceId : INDEX_NONE;

    bRunningEquipment = true;
    Super::ActivateAbility(Handle, Info, ActivationInfo, TriggerData);
}

bool UCTGA_EquipWeapon::IsPhaseValid(const UCTEquipmentComponent& Equipment, bool bUnequip) const
{
    const FCTEquipmentEntry* Entry = Equipment.FindEntry(GetPhaseSlot(bUnequip));
    return Entry && Entry->InstanceId == (bUnequip ? UnequipInstance : EquipInstance);
}

void UCTGA_EquipWeapon::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
    if (bRunningEquipment && IsEndAbilityValid(Handle, Info) && ScopeLockCount == 0)
    {
        bRunningEquipment = false;
        if (bWasCancelled || GetLastStateMachineResult() != EGAEResult::Succeeded)
        {
            if (UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Info->AvatarActor.Get()))
            {
                if (Info->IsNetAuthority())
                {
                    Equipment->SetEquipState(ECTEquipState::Unequipped);
                }
                Equipment->ResetVisualAttachment();
            }
        }
    }
    Super::EndAbility(Handle, Info, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
