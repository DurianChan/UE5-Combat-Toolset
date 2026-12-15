#include "Combo/CTComboTableValidator.h"

#include "Combo/CTComboTypes.h"

bool UCTComboTableValidator::CanValidateAsset_Implementation(const FAssetData&, UObject* Asset, FDataValidationContext&) const
{
    const UDataTable* Table = Cast<UDataTable>(Asset);
    return Table && Table->GetRowStruct() == FCTAttackRow::StaticStruct();
}

EDataValidationResult UCTComboTableValidator::ValidateLoadedAsset_Implementation(const FAssetData&, UObject* Asset,
    FDataValidationContext& Context)
{
    const EDataValidationResult Result = FCTAttackRow::ValidateGraph(*CastChecked<UDataTable>(Asset), Context);
    if (Result == EDataValidationResult::Valid)
    {
        AssetPasses(Asset);
    }
    return Result;
}
