#include "Blueprint/GAEAbilityBlueprint.h"

#include "Ability/GAEGameplayAbility.h"
#include "EdGraph/EdGraph.h"

#if WITH_EDITOR
void UGAEAbilityBlueprint::GetReparentingRules(TSet<const UClass*>& Allowed, TSet<const UClass*>& Disallowed) const
{
    Allowed.Add(UGAEGameplayAbility::StaticClass());
}

const UGAEAbilityBlueprint* UGAEAbilityBlueprint::GetParentStateMachineBlueprint() const
{
    for (const UClass* Parent = ParentClass; Parent; Parent = Parent->GetSuperClass())
    {
        if (const UGAEAbilityBlueprint* AbilityBlueprint = Cast<UGAEAbilityBlueprint>(Parent->ClassGeneratedBy))
        {
            return AbilityBlueprint;
        }
    }
    return nullptr;
}

UEdGraph* UGAEAbilityBlueprint::GetEffectiveStateMachineGraph() const
{
    const UGAEAbilityBlueprint* Parent = GetParentStateMachineBlueprint();
    return Parent && !bOverrideStateMachine ? Parent->GetEffectiveStateMachineGraph() : StateMachineGraph.Get();
}
#endif
