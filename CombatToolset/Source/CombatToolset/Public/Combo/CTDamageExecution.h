#pragma once

#include "GameplayEffectExecutionCalculation.h"
#include "CTDamageExecution.generated.h"

UCLASS()
class COMBATTOOLSET_API UCTDamageExecution : public UGameplayEffectExecutionCalculation
{
    GENERATED_BODY()
public:
    UCTDamageExecution();
    virtual void Execute_Implementation(const FGameplayEffectCustomExecutionParameters& Params,
        FGameplayEffectCustomExecutionOutput& Output) const override;
};
