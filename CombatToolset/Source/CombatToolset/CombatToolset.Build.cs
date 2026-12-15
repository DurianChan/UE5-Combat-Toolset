using UnrealBuildTool;

public class CombatToolset : ModuleRules
{
    public CombatToolset(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[]
        {
            "Core", "CoreUObject", "Engine", "GameplayAbilities", "GameplayTags", "GameplayTasks",
            "GameplayAbilityExtension", "NetCore", "EnhancedInput", "UMG", "AIModule", "NavigationSystem", "DeveloperSettings",
            "GameplayCameras", "MotionWarping", "InputCore", "NiagaraAnimNotifies"
        });
        PrivateDependencyModuleNames.AddRange(new[] { "GameplayMessageRuntime", "Niagara" });
    }
}
