using UnrealBuildTool;

public class GameplayAbilityExtensionEditor : ModuleRules
{
    public GameplayAbilityExtensionEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "GameplayAbilities", "GameplayTags", "GameplayAbilityExtension", "GameplayMessageRuntime",
            "UnrealEd", "Kismet", "KismetCompiler", "BlueprintGraph", "GraphEditor", "PropertyEditor",
            "AssetDefinition", "AssetTools", "AssetRegistry", "ToolMenus", "ClassViewer",
            "Slate", "SlateCore", "InputCore", "ApplicationCore", "EditorFramework", "GameplayTagsEditor"
        });
    }
}
