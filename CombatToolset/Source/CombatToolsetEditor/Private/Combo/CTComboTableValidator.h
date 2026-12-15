#pragma once

#include "EditorValidatorBase.h"
#include "CTComboTableValidator.generated.h"

UCLASS()
class UCTComboTableValidator : public UEditorValidatorBase
{
    GENERATED_BODY()

protected:
    virtual bool CanValidateAsset_Implementation(const FAssetData& Data, UObject* Asset, FDataValidationContext& Context) const override;
    virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData& Data, UObject* Asset, FDataValidationContext& Context) override;
};
