#include "Abilities/CTAbilitySet.h"

#include "Abilities/CTGameplayEffectValidation.h"
#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "GameplayEffect.h"

#if WITH_EDITOR
EDataValidationResult UCTAbilitySet::IsDataValid(FDataValidationContext& Context) const
{
    const auto Parent = Super::IsDataValid(Context);
    const auto Errors = Context.GetNumErrors();
    for (int32 Index = 0; Index < Effects.Num(); ++Index)
    {
        CTGameplayEffectValidation::Check(Effects[Index].Effect,
            FText::Format(INVTEXT("Effects[{0}]"), FText::AsNumber(Index)), Context);
    }
    return Parent == EDataValidationResult::Invalid || Context.GetNumErrors() > Errors
        ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif

void UCTAbilitySet::GiveToAbilitySystem(UAbilitySystemComponent* ASC, FCTAbilitySetGrantedHandles& OutHandles, UObject* Source) const
{
    if (!IsValid(ASC) || !ASC->IsOwnerActorAuthoritative())
    {
        return;
    }

    GiveAttributeSets(ASC, OutHandles);
    GiveAbilities(ASC, OutHandles, Source);
    ApplyEffects(ASC, OutHandles, Source, /* bAllowInstantEffects */ false);
}

void UCTAbilitySet::GiveAttributeSets(UAbilitySystemComponent* ASC, FCTAbilitySetGrantedHandles& OutHandles) const
{
    for (const TSubclassOf<UAttributeSet>& Class : AttributeSets)
    {
        if (Class && !ASC->GetSpawnedAttributes().ContainsByPredicate([Class](const UAttributeSet* Set) { return Set && Set->IsA(Class); }))
        {
            UAttributeSet* Set = NewObject<UAttributeSet>(ASC->GetOwner(), Class);
            ASC->AddAttributeSetSubobject(Set);
            OutHandles.Attributes.Add(Set);
        }
    }
}

void UCTAbilitySet::GiveAbilities(UAbilitySystemComponent* ASC, FCTAbilitySetGrantedHandles& OutHandles, UObject* Source) const
{
    for (const FCTAbilityGrant& Grant : Abilities)
    {
        if (Grant.Ability)
        {
            FGameplayAbilitySpec Spec(Grant.Ability, Grant.Level, INDEX_NONE, Source);
            Spec.GetDynamicSpecSourceTags().AppendTags(Grant.InputTags);
            if (Grant.InputTag.IsValid())
            {
                Spec.GetDynamicSpecSourceTags().AddTag(Grant.InputTag);
            }
            OutHandles.Abilities.Add(ASC->GiveAbility(Spec));
        }
    }
}

void UCTAbilitySet::ApplyEffects(UAbilitySystemComponent* ASC, FCTAbilitySetGrantedHandles& OutHandles, UObject* Source,
    bool bAllowInstantEffects) const
{
    for (const FCTEffectGrant& Grant : Effects)
    {
        const UGameplayEffect* Effect = Grant.Effect.GetDefaultObject();
        if (!Effect || !ensureMsgf(bAllowInstantEffects || Effect->DurationPolicy != EGameplayEffectDurationType::Instant,
            TEXT("Ability set effects must have a duration so they can be removed: %s"), *GetNameSafe(Effect)))
        {
            continue;
        }
        FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
        Context.AddSourceObject(Source);
        if (Effect->DurationPolicy == EGameplayEffectDurationType::Instant)
        {
            ASC->ApplyGameplayEffectToSelf(Effect, Grant.Level, Context);
            continue;
        }
        FGameplayEffectQuery Query;
        Query.EffectDefinition = Grant.Effect;
        TMap<FActiveGameplayEffectHandle, int32> PreviousStacks;
        for (const FActiveGameplayEffectHandle Active : ASC->GetActiveEffects(Query))
        {
            PreviousStacks.Add(Active, ASC->GetCurrentStackCount(Active));
        }
        const FActiveGameplayEffectHandle Handle = ASC->ApplyGameplayEffectToSelf(Effect, Grant.Level, Context);
        if (Handle.IsValid() && ASC->GetCurrentStackCount(Handle) > PreviousStacks.FindRef(Handle))
        {
            OutHandles.Effects.Add(Handle);
        }
    }
}

void FCTAbilitySetGrantedHandles::TakeFromAbilitySystem(UAbilitySystemComponent* ASC)
{
    if (!IsValid(ASC) || !ASC->IsOwnerActorAuthoritative())
    {
        return;
    }
    for (const FGameplayAbilitySpecHandle Handle : Abilities)
    {
        ASC->CancelAbilityHandle(Handle);
        ASC->ClearAbility(Handle);
    }
    for (const FActiveGameplayEffectHandle Handle : Effects)
    {
        ASC->RemoveActiveGameplayEffect(Handle, 1);
    }
    for (UAttributeSet* Set : Attributes)
    {
        ASC->RemoveSpawnedAttribute(Set);
    }
    Abilities.Reset();
    Effects.Reset();
    Attributes.Reset();
}
