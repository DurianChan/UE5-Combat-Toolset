#pragma once

#include "Core/GAETypes.h"
#include "GAETransitionTrigger.generated.h"

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced, Const)
class GAMEPLAYABILITYEXTENSION_API UGAETransitionTrigger : public UObject
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintNativeEvent, Category="State Machine")
    TArray<FGAEEventInterest> GetInterests() const;
    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const;

    UFUNCTION(BlueprintNativeEvent, Category="State Machine")
    bool Matches(const FGAEExecutionContext& Context) const;
    virtual bool Matches_Implementation(const FGAEExecutionContext& Context) const;
};
