#include "Defense/CTAnimNotifies_Defense.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Defense/CTGA_Defense.h"
#include "Hitbox/CTHitLibrary.h"

UCTAnimNotifyState_DefenseWindow::UCTAnimNotifyState_DefenseWindow()
{
    bIsNativeBranchingPoint = true;
}

void UCTAnimNotifyState_DefenseWindow::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    UpdateWindow(Payload, true);
}

void UCTAnimNotifyState_DefenseWindow::BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload)
{
    UpdateWindow(Payload, false);
}

void UCTAnimNotifyState_DefenseWindow::UpdateWindow(const FBranchingPointNotifyPayload& Payload, bool bBegin) const
{
    const auto* Owner = Payload.SkelMeshComponent ? Payload.SkelMeshComponent->GetOwner() : nullptr;
    const auto* ASC = UCTHitLibrary::FindAbilitySystem(Owner);
    if (auto* Ability = ASC ? Cast<UCTGA_Defense>(ASC->GetAnimatingAbility()) : nullptr)
    {
        Ability->UpdateWindow(Payload.SequenceAsset, Payload.MontageInstanceID, Window, bBegin);
    }
}

UCTAnimNotify_CounterDamage::UCTAnimNotify_CounterDamage()
{
    bIsNativeBranchingPoint = true;
}

void UCTAnimNotify_CounterDamage::BranchingPointNotify(FBranchingPointNotifyPayload& Payload)
{
    const auto* Owner = Payload.SkelMeshComponent ? Payload.SkelMeshComponent->GetOwner() : nullptr;
    const auto* ASC = Owner && Owner->HasAuthority() ? UCTHitLibrary::FindAbilitySystem(Owner) : nullptr;
    auto* Ability = ASC ? Cast<UCTGA_ParriedReaction>(ASC->GetAnimatingAbility()) : nullptr;
    const auto* Anim = Payload.SkelMeshComponent ? Payload.SkelMeshComponent->GetAnimInstance() : nullptr;
    const auto* Montage = Cast<UAnimMontage>(Payload.SequenceAsset);
    const auto* Instance = Anim && Montage ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
    if (Ability && Ability->GetCurrentStateName() == TEXT("Victim") && Instance && Instance->GetInstanceID() == Payload.MontageInstanceID)
    {
        Ability->ApplyCounterDamage();
    }
}
