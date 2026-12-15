using UnrealBuildTool;

public class CombatToolsetEditor : ModuleRules
{
    public CombatToolsetEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "Core", "CoreUObject", "Engine", "CombatToolset", "GameplayAbilities", "GameplayTags",
            "GameplayAbilityExtension", "UnrealEd", "DataValidation", "AnimGraph", "BlueprintGraph", "AnimGraphRuntime"
        });
    }
}
