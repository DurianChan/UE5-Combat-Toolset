#include "Abilities/CTCombatAttributes.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "AI/CTCombatAI.h"
#include "GameFramework/Pawn.h"
#include "CTGameplayTags.h"
#include "Defense/CTDefenseLibrary.h"
#include "GameplayEffectExtension.h"
#include "GameplayEffectAggregator.h"
#include "Hitbox/CTHitLibrary.h"
#include "Net/UnrealNetwork.h"

void UCTCombatAttributes::ClampAttribute(const FGameplayAttribute& Attribute, float& Value) const
{
    if (Attribute == GetPostureAttribute())
    {
        Value = FMath::Clamp(Value, 0.f, MaxPosture.GetCurrentValue());
    }
    else if (Attribute == GetHealthAttribute())
    {
        Value = FMath::Clamp(Value, 0.f, MaxHealth.GetCurrentValue());
    }
    else if (Attribute == GetMaxPostureAttribute() || Attribute == GetMaxHealthAttribute())
    {
        Value = FMath::Max(0.f, Value);
    }
}

void UCTCombatAttributes::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
    Super::PreAttributeBaseChange(Attribute, NewValue);
    ClampAttribute(Attribute, NewValue);
}

void UCTCombatAttributes::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
    Super::PreAttributeChange(Attribute, NewValue);
    ClampAttribute(Attribute, NewValue);
}

void UCTCombatAttributes::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
    Super::PostAttributeChange(Attribute, OldValue, NewValue);
    if (NewValue < OldValue)
    {
        const bool bIsHealth = Attribute == GetMaxHealthAttribute();
        if (bIsHealth || Attribute == GetMaxPostureAttribute())
        {
            if (UAbilitySystemComponent* ASC = GetOwningAbilitySystemComponent())
            {
                const FGameplayAttribute Resource = bIsHealth ? GetHealthAttribute() : GetPostureAttribute();
                const float Base = ASC->GetNumericAttributeBase(Resource);
                // Re-evaluate modifiers even if only the current value exceeds the new cap.
                if (Base > NewValue || ASC->GetNumericAttribute(Resource) > NewValue)
                {
                    ASC->SetNumericAttributeBase(Resource, FMath::Min(Base, NewValue));
                }
            }
        }
    }
}

bool UCTCombatAttributes::PreGameplayEffectExecute(FGameplayEffectModCallbackData& Data)
{
    if (!Super::PreGameplayEffectExecute(Data))
    {
        return false;
    }
    // Direct and periodic effects bypass the hit query. GAS copies instant specs,
    // so match the unique impact context as well as the effect definition.
    const auto& Mod = Data.EvaluatedData;
    const auto* Combat = Cast<UCTAbilitySystemComponent>(&Data.Target);
    if (Combat && (Combat->IsExecuting() || Combat->HasMatchingGameplayTag(CTGameplayTags::Counter)) &&
        (Mod.Attribute == GetHealthAttribute() || Mod.Attribute == GetPostureAttribute()))
    {
        const auto* Impact = Combat->PairedImpactSpec;
        if (!Impact || Impact->Def != Data.EffectSpec.Def ||
            Impact->GetContext().Get() != Data.EffectSpec.GetContext().Get())
        {
            const float Base = Data.Target.GetNumericAttributeBase(Mod.Attribute);
            if (FAggregator::StaticExecModOnBaseValue(Base, Mod.ModifierOp, Mod.Magnitude) < Base) return false;
        }
    }
    if (Data.EvaluatedData.Attribute == GetHealthAttribute())
    {
        HealthBeforeExecute = Health.GetCurrentValue();
    }
    else if (Data.EvaluatedData.Attribute == GetPostureAttribute())
    {
        PostureBeforeExecute = Posture.GetCurrentValue();
        // Only scale regeneration ticks, preserving instant refunds and costs.
        if (Data.EffectSpec.GetPeriod() > 0.f && Data.EvaluatedData.ModifierOp == EGameplayModOp::Additive &&
            Data.EvaluatedData.Magnitude > 0.f)
        {
            if (Data.Target.HasMatchingGameplayTag(CTGameplayTags::StateAttacking) ||
                Data.Target.HasMatchingGameplayTag(CTGameplayTags::HitReactLocked) ||
                Data.Target.HasMatchingGameplayTag(CTGameplayTags::Staggered)) return false;
            const float Fraction = Health.GetCurrentValue() / FMath::Max(1.f, MaxHealth.GetCurrentValue());
            Data.EvaluatedData.Magnitude *= FMath::Clamp(Fraction, .1f, 1.f);
            if (Data.Target.HasMatchingGameplayTag(CTGameplayTags::Blocking)) Data.EvaluatedData.Magnitude *= 2.f;
            const auto* Pawn = Cast<APawn>(Data.Target.GetAvatarActor());
            const auto* AI = Pawn && !Pawn->IsPlayerControlled() ? Pawn->FindComponentByClass<UCTCombatAIComponent>() : nullptr;
            if (AI && AI->Profile && AI->Profile->Role != ECTAIRole::Companion)
            {
                Data.EvaluatedData.Magnitude *= FMath::Clamp(AI->Profile->PostureRegenScale, 0.f, 1.f);
            }
        }
    }
    return true;
}

void UCTCombatAttributes::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
    Super::PostGameplayEffectExecute(Data);
    const FGameplayAttribute& Attribute = Data.EvaluatedData.Attribute;
    const float Before = HealthBeforeExecute;
    if (Attribute == GetPostureAttribute() || Attribute == GetHealthAttribute())
    {
        const float Base = Data.Target.GetNumericAttributeBase(Attribute);
        float Clamped = Base;
        ClampAttribute(Attribute, Clamped);
        if (Clamped != Base)
        {
            Data.Target.SetNumericAttributeBase(Attribute, Clamped);
        }
    }
    if (Attribute == GetHealthAttribute() && Before > 0.f && Health.GetCurrentValue() <= 0.f)
    {
        if (auto* ASC = Cast<UCTAbilitySystemComponent>(&Data.Target))
        {
            ASC->NotifyDeath(Data.EffectSpec.GetContext());
        }
    }
    if (Attribute == GetPostureAttribute() && PostureBeforeExecute > 0.f && Posture.GetCurrentValue() <= 0.f &&
        Data.EffectSpec.GetSetByCallerMagnitude(CTGameplayTags::PostureDamage, false, 0.f) < 0.f)
    {
        const auto* Source = Data.EffectSpec.GetContext().GetInstigatorAbilitySystemComponent();
        if (Source && Source != &Data.Target &&
            UCTHitLibrary::GetTeamAttitude(Source->GetAvatarActor(), Data.Target.GetAvatarActor()) == ETeamAttitude::Hostile)
        {
            CTDefenseLibrary::TryStagger(Data.Target);
        }
    }
}

void UCTCombatAttributes::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION_NOTIFY(UCTCombatAttributes, Posture, COND_None, REPNOTIFY_Always);
    DOREPLIFETIME_CONDITION_NOTIFY(UCTCombatAttributes, MaxPosture, COND_None, REPNOTIFY_Always);
    DOREPLIFETIME_CONDITION_NOTIFY(UCTCombatAttributes, Health, COND_None, REPNOTIFY_Always);
    DOREPLIFETIME_CONDITION_NOTIFY(UCTCombatAttributes, MaxHealth, COND_None, REPNOTIFY_Always);
    DOREPLIFETIME_CONDITION_NOTIFY(UCTCombatAttributes, AttackPower, COND_None, REPNOTIFY_Always);
    DOREPLIFETIME_CONDITION_NOTIFY(UCTCombatAttributes, AttackSpeed, COND_None, REPNOTIFY_Always);
}

void UCTCombatAttributes::OnRep_Health(const FGameplayAttributeData& Previous)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(UCTCombatAttributes, Health, Previous);
}

void UCTCombatAttributes::OnRep_MaxHealth(const FGameplayAttributeData& Previous)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(UCTCombatAttributes, MaxHealth, Previous);
}

void UCTCombatAttributes::OnRep_AttackPower(const FGameplayAttributeData& Previous)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(UCTCombatAttributes, AttackPower, Previous);
}

void UCTCombatAttributes::OnRep_AttackSpeed(const FGameplayAttributeData& Previous)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(UCTCombatAttributes, AttackSpeed, Previous);
}

void UCTCombatAttributes::OnRep_Posture(const FGameplayAttributeData& Previous)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(UCTCombatAttributes, Posture, Previous);
}

void UCTCombatAttributes::OnRep_MaxPosture(const FGameplayAttributeData& Previous)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(UCTCombatAttributes, MaxPosture, Previous);
}
