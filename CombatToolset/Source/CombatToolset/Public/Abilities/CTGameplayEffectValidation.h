#pragma once

#if WITH_EDITOR
#include "CTGameplayTags.h"
#include "GameplayEffect.h"
#include "Misc/DataValidation.h"

namespace CTGameplayEffectValidation
{
inline void Check(const UClass* Effect, const FText& Field, FDataValidationContext& Context)
{
    if (Effect && !Effect->HasAnyClassFlags(CLASS_CompiledFromBlueprint))
    {
        Context.AddError(FText::Format(INVTEXT("{0} must reference a Gameplay Effect Blueprint, not the native class {1}."),
            Field, FText::FromString(Effect->GetPathName())));
    }
}

inline void CheckScopedArmor(TSubclassOf<UGameplayEffect> Effect, const FText& Field, FDataValidationContext& Context)
{
    Check(Effect, Field, Context);
    if (const auto* Defaults = Effect.GetDefaultObject())
    {
        if (Defaults->DurationPolicy == EGameplayEffectDurationType::Instant)
        {
            Context.AddError(FText::Format(INVTEXT("{0} must have a duration or be infinite."), Field));
        }
        if (!Defaults->GetGrantedTags().HasTag(CTGameplayTags::ArmorLight) &&
            !Defaults->GetGrantedTags().HasTag(CTGameplayTags::ArmorHeavy))
        {
            Context.AddError(FText::Format(INVTEXT("{0} must grant State.Armor.Light or State.Armor.Heavy."), Field));
        }
        // GetStackingType is not exported by the installed engine.
        PRAGMA_DISABLE_DEPRECATION_WARNINGS
        const bool bStacks = Defaults->StackingType != EGameplayEffectStackingType::None;
        PRAGMA_ENABLE_DEPRECATION_WARNINGS
        if (bStacks)
        {
            Context.AddWarning(FText::Format(INVTEXT("{0} should use independent effect instances for overlapping armor scopes."), Field));
        }
    }
}
}
#endif
