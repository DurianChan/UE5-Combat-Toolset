#include "Transitions/GAEBuiltinConditions.h"

#include "Ability/GAEGameplayAbility.h"
#include "AbilitySystemComponent.h"

bool UGAECondition_HasTag::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    if (!Context.ASC || (Query.IsEmpty() && !Tag.IsValid()))
    {
        return false;
    }
    FGameplayTagContainer Tags;
    Context.ASC->GetOwnedGameplayTags(Tags);
    return (!Tag.IsValid() || Tags.HasTag(Tag)) && (Query.IsEmpty() || Query.Matches(Tags));
}

bool UGAECondition_Compare::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    double A = 0;
    double B = 0;
    if (!Left.Resolve(Context, A) || !Right.Resolve(Context, B) || !FMath::IsFinite(A) || !FMath::IsFinite(B))
    {
        return false;
    }

    switch (Comparison)
    {
    case EGAEComparison::Equal: return A == B;
    case EGAEComparison::NotEqual: return A != B;
    case EGAEComparison::Less: return A < B;
    case EGAEComparison::LessOrEqual: return A <= B;
    case EGAEComparison::Greater: return A > B;
    case EGAEComparison::GreaterOrEqual: return A >= B;
    }
    return false;
}

bool UGAECondition_CanCommit::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    return Context.Ability && Context.Ability->CommitCheck(Context.SpecHandle, Context.GetActorInfo(),
        Context.Ability->GetCurrentActivationInfo());
}
