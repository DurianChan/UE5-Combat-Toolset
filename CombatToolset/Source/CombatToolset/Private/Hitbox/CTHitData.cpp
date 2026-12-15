#include "Hitbox/CTHitData.h"

#include "Hitbox/CTHitboxTypes.h"

#include "GameplayEffect.h"

bool FCTHitData::operator==(const FCTHitData& Other) const
{
    return DamageMultiplier == Other.DamageMultiplier && PostureDamage == Other.PostureDamage && Reaction == Other.Reaction &&
        AttackerHitStop == Other.AttackerHitStop && AttackTags == Other.AttackTags &&
        HitCue == Other.HitCue && DamageEffect.Get() == Other.DamageEffect.Get() &&
        SetByCaller.OrderIndependentCompareEqual(Other.SetByCaller);
}

void FCTHitOverride::Apply(FCTHitData& Hit) const
{
    if (bOverrideDamageMultiplier)
    {
        Hit.DamageMultiplier = DamageMultiplier;
    }
    if (bOverrideReaction)
    {
        Hit.Reaction = Reaction;
    }
    if (bOverrideAttackerHitStop)
    {
        Hit.AttackerHitStop = AttackerHitStop;
    }
    if (bOverrideHitCue)
    {
        Hit.HitCue = HitCue;
    }
    if (DamageEffect)
    {
        Hit.DamageEffect = DamageEffect;
    }
    Hit.AttackTags.AppendTags(ExtraAttackTags);
    Hit.SetByCaller.Append(ExtraSetByCaller);
}

void FCTHitPresentation::SetFrom(const FCTHitPayload& Payload)
{
    Reaction = Payload.HitData.Reaction;
    AttackerHitStop = Payload.HitData.AttackerHitStop;
    PostureDamage = Payload.HitData.PostureDamage;
    AttackTags = Payload.AttackTags;
    HitCue = Payload.HitCue;
}

FCTHitData FCTHitPresentation::MakeHitData() const
{
    FCTHitData Data;
    Data.Reaction = Reaction;
    Data.AttackerHitStop = AttackerHitStop;
    Data.PostureDamage = PostureDamage;
    Data.AttackTags = AttackTags;
    Data.HitCue = HitCue;
    return Data;
}
