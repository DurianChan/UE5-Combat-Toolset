#pragma once

#include "AttributeSet.h"
#include "Core/GAETypes.h"
#include "GAEValue.generated.h"

UENUM(BlueprintType)
enum class EGAEValueSource : uint8
{
    Constant, AbilityVariable, EventPayload, Attribute
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEFloatValue
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Value")
    EGAEValueSource Source = EGAEValueSource::Constant;

    UPROPERTY(EditAnywhere, Category="Value", meta=(EditCondition="Source == EGAEValueSource::Constant", EditConditionHides))
    double Constant = 0;

    UPROPERTY(EditAnywhere, Category="Value", meta=(EditCondition="Source == EGAEValueSource::AbilityVariable || Source == EGAEValueSource::EventPayload", EditConditionHides))
    FName Field;

    UPROPERTY(EditAnywhere, Category="Value", meta=(EditCondition="Source == EGAEValueSource::Attribute", EditConditionHides))
    FGameplayAttribute Attribute;

    bool Resolve(const FGAEExecutionContext& Context, double& OutValue) const;
    static bool ReadNumeric(const UStruct* Type, const void* Container, FName Field, double& OutValue);
};
