#include "Abilities/CTEquipmentActions.h"
#include "Animation/CTCombatAnimSet.h"

#include "Abilities/CTGA_EquipWeapon.h"
#include "CTGameplayTags.h"
#include "Equipment/CTEquipmentComponent.h"

namespace
{
FGameplayTag PhaseSlot(const FGAEExecutionContext& Context, const UCTEquipmentComponent& Equipment, bool bUnequip)
{
    if (const UCTGA_EquipWeapon* Ability = Cast<UCTGA_EquipWeapon>(Context.Ability))
    {
        return Ability->GetPhaseSlot(bUnequip);
    }
    return Equipment.GetActiveSlot();
}

bool SetState(const FGAEExecutionContext& Context, ECTEquipState State)
{
    UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
    if (!Equipment)
    {
        return false;
    }
    const bool bAuthority = Context.Avatar->HasAuthority();
    if (State == ECTEquipState::Equipped || State == ECTEquipState::Unequipped)
    {
        Equipment->ApplySlotAttachment(PhaseSlot(Context, *Equipment, State == ECTEquipState::Unequipped), State);
    }
    return !bAuthority || Equipment->SetEquipState(State);
}
}

UCTAction_PlayEquipmentMontage::UCTAction_PlayEquipmentMontage()
{
    bTick = true;
}

void UCTAction_PlayEquipmentMontage::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    if (const UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar))
    {
        PlaybackSlot = Slot.IsValid() ? Slot : PhaseSlot(Context, *Equipment, bUnequip);
        if (const FCTEquipmentEntry* Entry = Equipment->FindEntry(PlaybackSlot))
        {
            InstanceId = Entry->InstanceId;
        }
    }
    OnTick_Implementation(Context, 0.f);
}

void UCTAction_PlayEquipmentMontage::OnTick_Implementation(const FGAEExecutionContext& Context, float)
{
    const UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
    const UCTGA_EquipWeapon* Ability = Cast<UCTGA_EquipWeapon>(Context.Ability);
    const FCTEquipmentEntry* Entry = Equipment ? Equipment->FindEntry(PlaybackSlot) : nullptr;
    if (!Entry || Entry->InstanceId != InstanceId || (Ability && !Ability->IsPhaseValid(*Equipment, bUnequip)))
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    if (bStarted || !Equipment->IsRowReady(Entry->RowName))
    {
        return;
    }

    const FCTWeaponRow* Row = Equipment->FindRow(Entry->RowName);
    if (!Row)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    bStarted = true;
    const FGameplayTag Animation = bUnequip ? Row->UnequipAnimationTag : Row->EquipAnimationTag;
    Montage = UCTCombatAnimSet::ForActor<UAnimMontage>(Context.Avatar, Animation);
    if (!Animation.IsValid())
    {
        FinishAction();
    }
    else if (!Montage)
    {
        FinishAction(EGAEResult::Failed);
    }
    else
    {
        if (bUnequip && Row->ShouldFinishUnequipAtMontageEnd())
        {
            PreviousCompletion = Completion;
            Completion = EGAEMontageCompletion::Completed;
        }
        Super::OnEnter_Implementation(Context);
    }
}

void UCTAction_PlayEquipmentMontage::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    if (Montage)
    {
        Super::OnExit_Implementation(Context, Reason);
    }
    if (PreviousCompletion.IsSet())
    {
        Completion = PreviousCompletion.GetValue();
        PreviousCompletion.Reset();
    }
    Montage = nullptr;
    PlaybackSlot = {};
    InstanceId = INDEX_NONE;
    bStarted = false;
}

UCTAction_SetEquipState::UCTAction_SetEquipState()
{
    Events.Add({EGAEEventSource::GameplayEvent, CTGameplayTags::EventAttach});
}

void UCTAction_SetEquipState::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    if (const UCTGA_EquipWeapon* Ability = Cast<UCTGA_EquipWeapon>(Context.Ability))
    {
        const UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
        const bool bUnequip = State == ECTEquipState::Unequipping || State == ECTEquipState::Unequipped;
        if (!Equipment || !Ability->IsPhaseValid(*Equipment, bUnequip))
        {
            FinishAction(EGAEResult::Failed);
            return;
        }
    }
    const bool bSuccess = !bSetStateOnEnter || SetState(Context, State);
    if (!bSuccess || !bCommitOnAttach)
    {
        FinishAction(bSuccess ? EGAEResult::Succeeded : EGAEResult::Failed);
    }
}

void UCTAction_SetEquipState::OnEvent_Implementation(const FGAEExecutionContext& Context)
{
    if (!bCommitOnAttach || !Context.Event.bHasGameplayEvent ||
        Context.Event.GameplayEvent.EventMagnitude != static_cast<float>(AttachedState))
    {
        return;
    }
    const UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
    if (!Equipment)
    {
        return;
    }
    const bool bUnequip = AttachedState == ECTEquipState::Unequipped;
    if (const UCTGA_EquipWeapon* Ability = Cast<UCTGA_EquipWeapon>(Context.Ability);
        Ability && !Ability->IsPhaseValid(*Equipment, bUnequip))
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    const FGameplayTag Slot = PhaseSlot(Context, *Equipment, bUnequip);
    const FCTWeaponRow* Row = Equipment->FindRow(Equipment->GetWeaponInSlot(Slot));
    if (bUnequip && Row && Row->ShouldFinishUnequipAtMontageEnd())
    {
        return;
    }
    if (Context.Event.GameplayEvent.TargetTags.HasTagExact(Slot))
    {
        FinishAction(SetState(Context, AttachedState) ? EGAEResult::Succeeded : EGAEResult::Failed);
    }
}

void UCTAction_SetEquipState::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    if (bRollbackOnExit && Reason != EGAEExitReason::Transition)
    {
        if (UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar))
        {
            if (Context.Avatar->HasAuthority())
            {
                Equipment->SetEquipState(ECTEquipState::Unequipped);
            }
            Equipment->ApplyVisualAttachment(ECTEquipState::Unequipped);
        }
    }
}

void UCTAction_SwitchWeapon::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
    if (!Equipment)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    const UCTGA_EquipWeapon* Ability = Cast<UCTGA_EquipWeapon>(Context.Ability);
    const FGameplayTag Target = Slot.IsValid() ? Slot : Ability ? Ability->GetPhaseSlot(false)
        : Equipment->ResolveRequestedSlot(Context.Event.bHasGameplayEvent ? &Context.Event.GameplayEvent : nullptr);
    const bool bSucceeded = Target.IsValid() && Equipment->FindEntry(Target) &&
        (!Context.Avatar->HasAuthority() || Equipment->SetActiveSlot(Target));
    FinishAction(bSucceeded ? EGAEResult::Succeeded : EGAEResult::Failed);
}
