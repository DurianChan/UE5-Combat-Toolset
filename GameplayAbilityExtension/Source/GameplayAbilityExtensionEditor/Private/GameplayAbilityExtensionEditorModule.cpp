#include "Ability/GAEGameplayAbility.h"
#include "Blueprint/GAEAbilityBlueprint.h"
#include "Compiler/GAEAbilityBlueprintCompiler.h"
#include "Customization/GAEDetails.h"
#include "KismetCompilerModule.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ToolMenus.h"

class FGameplayAbilityExtensionEditorModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        FKismetCompilerContext::RegisterCompilerForBP(UGAEAbilityBlueprint::StaticClass(),
            [](UBlueprint* Blueprint, FCompilerResultsLog& Log, const FKismetCompilerOptions& Options)
            {
                return MakeShared<FGAEAbilityBlueprintCompilerContext>(Blueprint, Log, Options);
            });
        FModuleManager::LoadModuleChecked<IKismetCompilerInterface>(KISMET_COMPILER_MODULENAME)
            .OverrideBPTypeForClass(UGAEGameplayAbility::StaticClass(), UGAEAbilityBlueprint::StaticClass());
        RegisterGAEDetails(FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")));
    }

    virtual void ShutdownModule() override
    {
        UToolMenus::UnregisterOwner(TEXT("GameplayAbilityExtensionEditor"));
        if (FPropertyEditorModule* Properties = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
        {
            UnregisterGAEDetails(*Properties);
        }
    }

};

IMPLEMENT_MODULE(FGameplayAbilityExtensionEditorModule, GameplayAbilityExtensionEditor)
