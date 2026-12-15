#include "Asset/GAEAbilityBlueprintFactory.h"

#include "Ability/GAEGameplayAbility.h"
#include "AssetTypeCategories.h"
#include "Blueprint/GAEAbilityBlueprint.h"
#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Graph/GAEStateMachineGraph.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/SClassPickerDialog.h"
#include "Modules/ModuleManager.h"
#include "Toolkit/GAEAbilityBlueprintEditor.h"

#define LOCTEXT_NAMESPACE "GAEAsset"

namespace
{
class FGAEAbilityParentFilter : public IClassViewerFilter
{
public:
    virtual bool IsClassAllowed(const FClassViewerInitializationOptions& Options, const UClass* Class,
        TSharedRef<FClassViewerFilterFuncs> Funcs) override
    {
        return Class->IsChildOf<UGAEGameplayAbility>() && FKismetEditorUtilities::CanCreateBlueprintOfClass(Class);
    }

    virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& Options,
        const TSharedRef<const IUnloadedBlueprintData> Data, TSharedRef<FClassViewerFilterFuncs> Funcs) override
    {
        return Data->IsChildOf(UGAEGameplayAbility::StaticClass()) &&
            !Data->HasAnyClassFlags(CLASS_Deprecated | CLASS_NewerVersionExists);
    }
};
}

UGAEAbilityBlueprintFactory::UGAEAbilityBlueprintFactory()
{
    bCreateNew = true;
    bEditAfterNew = true;
    SupportedClass = UGAEAbilityBlueprint::StaticClass();
    ParentClass = UGAEGameplayAbility::StaticClass();
}

FText UGAEAbilityBlueprintFactory::GetDisplayName() const
{
    return LOCTEXT("AssetName", "Gameplay Ability (State Machine)");
}

uint32 UGAEAbilityBlueprintFactory::GetMenuCategories() const
{
    return EAssetTypeCategories::Gameplay;
}

bool UGAEAbilityBlueprintFactory::ConfigureProperties()
{
    FClassViewerInitializationOptions Options;
    Options.Mode = EClassViewerMode::ClassPicker;
    Options.DisplayMode = EClassViewerDisplayMode::TreeView;
    Options.bShowUnloadedBlueprints = true;
    Options.ClassFilters.Add(MakeShared<FGAEAbilityParentFilter>());
    UClass* Selected = nullptr;
    if (SClassPickerDialog::PickClass(LOCTEXT("ParentClass", "Choose Gameplay Ability Parent"),
        Options, Selected, UGAEGameplayAbility::StaticClass()))
    {
        ParentClass = Selected;
        return ParentClass != nullptr;
    }
    return false;
}

UObject* UGAEAbilityBlueprintFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
    UObject* Context, FFeedbackContext* Warn)
{
    if (!ParentClass || !ParentClass->IsChildOf<UGAEGameplayAbility>() ||
        !FKismetEditorUtilities::CanCreateBlueprintOfClass(ParentClass))
    {
        return nullptr;
    }
    UGAEAbilityBlueprint* Blueprint = CastChecked<UGAEAbilityBlueprint>(FKismetEditorUtilities::CreateBlueprint(
        ParentClass, Parent, Name, BPTYPE_Normal, UGAEAbilityBlueprint::StaticClass(),
        UBlueprintGeneratedClass::StaticClass(), TEXT("GAEAbilityBlueprintFactory")));
    if (!Blueprint->GetParentStateMachineBlueprint())
    {
        Blueprint->StateMachineGraph = UGAEStateMachineGraph::Create(*Blueprint);
    }
    return Blueprint;
}

FText UAssetDefinition_GAEAbilityBlueprint::GetAssetDisplayName() const
{
    return LOCTEXT("AssetName", "Gameplay Ability (State Machine)");
}

FLinearColor UAssetDefinition_GAEAbilityBlueprint::GetAssetColor() const
{
    return FLinearColor(0.11f, 0.62f, 0.83f);
}

TSoftClassPtr<UObject> UAssetDefinition_GAEAbilityBlueprint::GetAssetClass() const
{
    return UGAEAbilityBlueprint::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_GAEAbilityBlueprint::GetAssetCategories() const
{
    static const FAssetCategoryPath Categories[] = {EAssetCategoryPaths::Gameplay};
    return Categories;
}

EAssetCommandResult UAssetDefinition_GAEAbilityBlueprint::OpenAssets(const FAssetOpenArgs& Args) const
{
    for (UGAEAbilityBlueprint* Blueprint : Args.LoadObjects<UGAEAbilityBlueprint>())
    {
        if (!Blueprint->GetParentStateMachineBlueprint() && !Blueprint->StateMachineGraph)
        {
            Blueprint->StateMachineGraph = UGAEStateMachineGraph::Create(*Blueprint);
            Blueprint->MarkPackageDirty();
        }
        TSharedRef<FGAEAbilityBlueprintEditor> Editor = MakeShared<FGAEAbilityBlueprintEditor>();
        Editor->InitBlueprintEditor(Args.GetToolkitMode(), Args.ToolkitHost, {Blueprint}, false);
    }
    return EAssetCommandResult::Handled;
}

#undef LOCTEXT_NAMESPACE
