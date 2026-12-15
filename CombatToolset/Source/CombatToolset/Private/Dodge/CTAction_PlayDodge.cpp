#include "Dodge/CTAction_PlayDodge.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CTGameplayTags.h"
#include "Dodge/CTGA_Dodge.h"

UCTAction_PlayDodge::UCTAction_PlayDodge()
{
    Completion = EGAEMontageCompletion::Completed;
}

void UCTAction_PlayDodge::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    auto& Dodge = *CastChecked<UCTGA_Dodge>(Context.Ability);
    const auto* Input = FCTDodgeInputTargetData::Find(Context.Event.bHasGameplayEvent ? &Context.Event.GameplayEvent : nullptr);
    Montage = Dodge.ActiveMontage;
    if (!Montage)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }

    if (Input && !Input->bStrafe && !Input->MoveInput.IsNearlyZero())
    {
        Context.Avatar->SetActorRotation(FRotator(0, Input->MoveInput.Rotation().Yaw, 0), ETeleportType::TeleportPhysics);
    }
    PlayRate.Constant = Dodge.PlayRate;
    Dodge.SetDodgeTag(CTGameplayTags::DodgeLocked, Dodge.bOwnsLockedTag, true);
    Super::OnEnter_Implementation(Context);
    const auto* Info = Context.GetActorInfo();
    UAnimInstance* Anim = Info ? Info->GetAnimInstance() : nullptr;
    if (const FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
        Instance && Context.ASC->GetAnimatingAbility() == Context.Ability)
    {
        Dodge.ActivePlaybackId = Instance->GetInstanceID();
    }
}

void UCTAction_PlayDodge::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    CastChecked<UCTGA_Dodge>(Context.Ability)->ClearDodgeTags();
    Super::OnExit_Implementation(Context, Reason);
    Montage = nullptr;
}
