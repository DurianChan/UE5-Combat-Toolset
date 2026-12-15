#pragma once

#include "AssetDefinitionDefault.h"
#include "Factories/Factory.h"
#include "GAEAbilityBlueprintFactory.generated.h"

UCLASS()
class UGAEAbilityBlueprintFactory : public UFactory
{
    GENERATED_BODY()
public:
    UGAEAbilityBlueprintFactory();
    virtual FText GetDisplayName() const override;
    virtual uint32 GetMenuCategories() const override;
    virtual bool ConfigureProperties() override;
    virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
        UObject* Context, FFeedbackContext* Warn) override;

    UPROPERTY()
    TObjectPtr<UClass> ParentClass;
};

UCLASS()
class UAssetDefinition_GAEAbilityBlueprint : public UAssetDefinitionDefault
{
    GENERATED_BODY()
public:
    virtual FText GetAssetDisplayName() const override;
    virtual FLinearColor GetAssetColor() const override;
    virtual TSoftClassPtr<UObject> GetAssetClass() const override;
    virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
    virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& Args) const override;
};
