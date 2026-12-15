#include "HitReact/CTHitReactionConfig.h"
#include "Animation/CTCombatAnimSet.h"

#include "Animation/AnimMontage.h"
#include "CTGameplayTags.h"
#if WITH_EDITOR
#include "HitReact/CTAnimNotifies_HitReact.h"
#include "Misc/DataValidation.h"
#endif

FVector FCTHitReactionConfig::ResolveKnockbackDirection(FVector TowardSource, FVector VictimForward, FVector MeleeForward) const
{
    if (KnockbackDirectionMode == ECTKnockbackDirectionMode::AttackerForward && !MeleeForward.IsNearlyZero())
    {
        return MeleeForward;
    }
    return TowardSource.IsNearlyZero() ? -VictimForward.GetSafeNormal2D() : -TowardSource;
}

bool FCTHitReactionConfig::IsConfigured() const
{
    return !NormalTags.IsEmpty() || !LargeTags.IsEmpty() || !StrengthToLevel.IsEmpty() ||
        DeathTag.IsValid() || !bFaceSourceOnLarge;
}

FGameplayTag FCTHitReactionConfig::FindTag(ECTHitReactLevel Level, ECTHitDirection Direction, int32 Variant) const
{
    if (Level == ECTHitReactLevel::Large)
    {
        return LargeTags.IsValidIndex(Variant) ? LargeTags[Variant] : FGameplayTag();
    }
    return Level == ECTHitReactLevel::Normal ? NormalTags.FindRef(Direction) : FGameplayTag();
}

ECTHitReactLevel FCTHitReactionConfig::ResolveLevel(FGameplayTag Strength) const
{
    if (const auto* Level = StrengthToLevel.Find(Strength))
    {
        return *Level;
    }
    return Strength == CTGameplayTags::HitHeavy || Strength == CTGameplayTags::HitVeryHeavy
        ? ECTHitReactLevel::Large : ECTHitReactLevel::Normal;
}

#if WITH_EDITOR
void FCTHitReactionConfig::Validate(FDataValidationContext& Context) const
{
    const auto CheckMontage = [&](FGameplayTag Ref)
    {
        const auto* Montage = UCTCombatAnimSet::Authored<UAnimMontage>(Ref);
        if (!Montage)
        {
            Context.AddWarning(INVTEXT("A hit reaction montage is missing."));
            return;
        }
        if (!Montage->SlotAnimTracks.ContainsByPredicate([](const FSlotAnimationTrack& Track)
            { return Track.SlotName == TEXT("FullBody"); }))
        {
            Context.AddWarning(FText::Format(INVTEXT("{0} requires the FullBody slot."), FText::FromName(Montage->GetFName())));
        }
        float LastEnd = -1.f;
        auto Notifies = Montage->Notifies;
        Notifies.Sort([](const FAnimNotifyEvent& A, const FAnimNotifyEvent& B)
            { return A.GetTriggerTime() < B.GetTriggerTime(); });
        for (const auto& Notify : Notifies)
        {
            if (Cast<UCTAnimNotifyState_HitReactWindow>(Notify.NotifyStateClass))
            {
                if (Notify.GetTriggerTime() < LastEnd)
                {
                    Context.AddWarning(FText::Format(INVTEXT("{0} has overlapping CT HitReact Windows."), FText::FromName(Montage->GetFName())));
                }
                LastEnd = FMath::Max(LastEnd, Notify.GetEndTriggerTime());
            }
        }
    };
    for (auto Direction : {ECTHitDirection::F, ECTHitDirection::FL, ECTHitDirection::FR,
        ECTHitDirection::L, ECTHitDirection::R, ECTHitDirection::B})
    {
        CheckMontage(NormalTags.FindRef(Direction));
    }
    if (LargeTags.IsEmpty())
    {
        Context.AddWarning(INVTEXT("No Large hit reaction montages configured."));
    }
    for (const auto& Large : LargeTags)
    {
        CheckMontage(Large);
    }
    CheckMontage(DeathTag);
}
#endif
