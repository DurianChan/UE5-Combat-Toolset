#pragma once

#include "Core/GAETypes.h"
#include "GAECondition.generated.h"

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced, Const)
class GAMEPLAYABILITYEXTENSION_API UGAECondition : public UObject
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintNativeEvent, Category="State Machine")
    bool Evaluate(const FGAEExecutionContext& Context) const;
    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const;
};

UENUM(BlueprintType)
enum class EGAEOperand : uint8
{
    And, Or
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEConditionRow
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Instanced, Category="Condition")
    TObjectPtr<UGAECondition> Condition = nullptr;

    UPROPERTY(EditAnywhere, Category="Condition")
    EGAEOperand Operand = EGAEOperand::And;

    UPROPERTY(EditAnywhere, Category="Condition", meta=(ClampMin="0", ClampMax="4"))
    int32 Indent = 0;

    UPROPERTY(EditAnywhere, Category="Condition")
    bool bInvert = false;
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEConditionExpression
{
    GENERATED_BODY()

    static constexpr int32 MaxIndent = 4;

    UPROPERTY(EditAnywhere, Category="Condition")
    TArray<FGAEConditionRow> Rows;

    bool Evaluate(const FGAEExecutionContext& Context) const;
    bool Normalize();
    int32 GetEffectiveIndent(int32 Index, int32 PreviousIndent) const;
};
