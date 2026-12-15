#pragma once

#include "Engine/Blueprint.h"
#include "GAEAbilityBlueprint.generated.h"

UCLASS()
class GAMEPLAYABILITYEXTENSION_API UGAEAbilityBlueprint : public UBlueprint
{
    GENERATED_BODY()
public:
#if WITH_EDITORONLY_DATA
    UPROPERTY()
    TObjectPtr<UEdGraph> StateMachineGraph;

    UPROPERTY()
    bool bOverrideStateMachine = false;
#endif

#if WITH_EDITOR
    virtual bool SupportedByDefaultBlueprintFactory() const override { return false; }
    virtual void GetReparentingRules(TSet<const UClass*>& Allowed, TSet<const UClass*>& Disallowed) const override;
    const UGAEAbilityBlueprint* GetParentStateMachineBlueprint() const;
    UEdGraph* GetEffectiveStateMachineGraph() const;
#endif
};
