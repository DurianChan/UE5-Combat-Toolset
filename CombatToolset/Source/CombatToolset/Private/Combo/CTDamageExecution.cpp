#include "Combo/CTDamageExecution.h"

#include "Abilities/CTCombatAttributes.h"
#include "AbilitySystemComponent.h"
#include "CTGameplayTags.h"

namespace
{
const FGameplayEffectAttributeCaptureDefinition& AttackPowerCapture()
{
    static const FGameplayEffectAttributeCaptureDefinition Capture(
        UCTCombatAttributes::GetAttackPowerAttribute(), EGameplayEffectAttributeCaptureSource::Source, true);
    return Capture;
}
}

UCTDamageExecution::UCTDamageExecution()
{
    RelevantAttributesToCapture.Add(AttackPowerCapture());
}

void UCTDamageExecution::Execute_Implementation(const FGameplayEffectCustomExecutionParameters& Params,
    FGameplayEffectCustomExecutionOutput& Output) const
{
    const FGameplayEffectSpec& Spec = Params.GetOwningSpec();
    const UAbilitySystemComponent* Target = Params.GetTargetAbilitySystemComponent();
    const FGameplayAttribute Health = UCTCombatAttributes::GetHealthAttribute();
    if (!Target || !Target->HasAttributeSetForAttribute(Health))
    {
        return;
    }
    FAggregatorEvaluateParameters Evaluation;
    Evaluation.SourceTags = Spec.CapturedSourceTags.GetAggregatedTags();
    Evaluation.TargetTags = Spec.CapturedTargetTags.GetAggregatedTags();
    float Power = 10.f;
    Params.AttemptCalculateCapturedAttributeMagnitude(AttackPowerCapture(), Evaluation, Power);
    const float Damage = Power * Spec.GetSetByCallerMagnitude(CTGameplayTags::DamageMultiplier, false, 1.f) *
        Spec.GetSetByCallerMagnitude(CTGameplayTags::DamageFalloff, false, 1.f) *
        (Target->HasMatchingGameplayTag(CTGameplayTags::Staggered) ? 1.5f : 1.f);
    if (FMath::IsFinite(Damage) && Damage > 0.f)
    {
        const float Applied = FMath::Min(Damage, Target->GetNumericAttributeBase(Health));
        if (Applied > 0.f)
        {
            Output.AddOutputModifier(FGameplayModifierEvaluatedData(Health, EGameplayModOp::Additive, -Applied));
        }
    }
}
