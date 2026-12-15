#pragma once

#include "GameplayCueNotify_Static.h"
#include "CTGC_DefenseImpact.generated.h"

class UNiagaraSystem;
class USoundBase;

UCLASS(Abstract, Blueprintable)
class COMBATTOOLSET_API UCTGC_DefenseImpact : public UGameplayCueNotify_Static
{
    GENERATED_BODY()

public:
    UPROPERTY(EditDefaultsOnly, Category="Defense")
    TObjectPtr<UNiagaraSystem> Sparks;

    UPROPERTY(EditDefaultsOnly, Category="Defense")
    TObjectPtr<USoundBase> ImpactSound;

    UPROPERTY(EditDefaultsOnly, Category="Defense", meta=(ClampMin="0"))
    float SparkScale = 1.f;

    virtual bool OnExecute_Implementation(AActor* Target, const FGameplayCueParameters& Parameters) const override;
};
