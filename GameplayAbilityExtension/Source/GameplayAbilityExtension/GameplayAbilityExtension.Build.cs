using UnrealBuildTool;

public class GameplayAbilityExtension : ModuleRules
{
    public GameplayAbilityExtension(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "GameplayAbilities", "GameplayTags",
            "GameplayTasks", "GameplayMessageRuntime", "NetCore", "DeveloperSettings"
        });
    }
}
