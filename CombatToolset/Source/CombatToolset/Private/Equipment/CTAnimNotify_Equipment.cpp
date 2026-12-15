#include "Equipment/CTAnimNotify_Equipment.h"
#include "Animation/CTCombatAnimSet.h"

#include "Abilities/CTGA_EquipWeapon.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "CTGameplayTags.h"
#include "Equipment/CTEquipmentComponent.h"

void UCTAnimNotify_EquipmentAttach::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    Super::Notify(MeshComp, Animation, EventReference);
    if (!MeshComp || !MeshComp->GetWorld() || !MeshComp->GetWorld()->IsGameWorld() ||
        (Attachment != ECTEquipState::Equipped && Attachment != ECTEquipState::Unequipped))
    {
        return;
    }
    AActor* Owner = MeshComp->GetOwner();
    UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Owner);
    if (!Equipment)
    {
        return;
    }

    FGameplayTag Slot = Equipment->GetActiveSlot();
    UAbilitySystemComponent* ASC = Equipment->GetAbilitySystem();
    const UCTGA_EquipWeapon* Ability = ASC ? Cast<UCTGA_EquipWeapon>(ASC->GetAnimatingAbility()) : nullptr;
    const FGameplayTag PhaseSlot = Ability ? Ability->GetPhaseSlot(Attachment == ECTEquipState::Unequipped) : FGameplayTag();
    if (PhaseSlot.IsValid())
    {
        Slot = PhaseSlot;
    }
    else if (Cast<UAnimMontage>(Animation))
    {
        // The replicated montage can start before the new active slot reaches a simulated proxy.
        FGameplayTag MatchingSlot;
        for (const FCTEquipmentEntry& Entry : Equipment->GetAllEntries())
        {
            const FCTWeaponRow* Row = Equipment->FindRow(Entry.RowName);
            if (Row && UCTCombatAnimSet::ForActor<UAnimMontage>(Owner, Attachment == ECTEquipState::Equipped ? Row->EquipAnimationTag : Row->UnequipAnimationTag) == Animation)
            {
                if (!MatchingSlot.IsValid() || Entry.SlotTag == Slot)
                {
                    MatchingSlot = Entry.SlotTag;
                }
            }
        }
        if (MatchingSlot.IsValid())
        {
            Slot = MatchingSlot;
        }
    }

    const FCTWeaponRow* Row = Equipment->FindRow(Equipment->GetWeaponInSlot(Slot));
    if (Attachment != ECTEquipState::Unequipped || !Row || !Row->ShouldFinishUnequipAtMontageEnd())
    {
        Equipment->ApplySlotAttachment(Slot, Attachment);
    }
    if (ASC && Slot.IsValid())
    {
        FGameplayEventData Event;
        Event.EventTag = CTGameplayTags::EventAttach;
        Event.Instigator = Owner;
        Event.Target = Owner;
        Event.TargetTags.AddTag(Slot);
        Event.EventMagnitude = static_cast<float>(Attachment);
        ASC->HandleGameplayEvent(Event.EventTag, &Event);
    }
}
