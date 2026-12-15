#include "Abilities/CTEquipmentConditions.h"

#include "Abilities/CTGA_EquipWeapon.h"
#include "Equipment/CTEquipmentComponent.h"

bool UCTCondition_HasEquipmentPhase::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    const auto* Ability = Cast<UCTGA_EquipWeapon>(Context.Ability);
    return Ability && Ability->GetPhaseSlot(bUnequip).IsValid();
}

bool UCTCondition_HasWeapon::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    const UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
    return Equipment && (Slot.IsValid() ? Equipment->FindEntry(Slot) != nullptr : !Equipment->GetAllEntries().IsEmpty());
}

bool UCTCondition_EquipState::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    const UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
    return Equipment && Equipment->GetEquipState() == State && (!Slot.IsValid() || Equipment->GetActiveSlot() == Slot);
}
