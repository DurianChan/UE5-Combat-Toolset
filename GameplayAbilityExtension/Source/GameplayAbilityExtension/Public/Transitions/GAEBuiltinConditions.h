#pragma once

#include "Core/GAECondition.h"
#include "Core/GAEValue.h"
#include "GAEBuiltinConditions.generated.h"

UENUM(BlueprintType)
enum class EGAEComparison : uint8
{
    Equal, NotEqual, Less, LessOrEqual, Greater, GreaterOrEqual
};

UCLASS(meta=(DisplayName="Has Tag / Tag Query"))
class GAMEPLAYABILITYEXTENSION_API UGAECondition_HasTag : public UGAECondition
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayTag Tag;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayTagQuery Query;

    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};

UCLASS(meta=(DisplayName="Compare Values"))
class GAMEPLAYABILITYEXTENSION_API UGAECondition_Compare : public UGAECondition
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGAEFloatValue Left;
    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEComparison Comparison = EGAEComparison::Equal;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGAEFloatValue Right;

    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};

UCLASS(meta=(DisplayName="Can Commit Ability"))
class GAMEPLAYABILITYEXTENSION_API UGAECondition_CanCommit : public UGAECondition
{
    GENERATED_BODY()
public:
    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};
