#pragma once

#include "Abilities/GameplayAbility.h"
#include "CTGA_Respawn.generated.h"

UCLASS()
class COMBATTOOLSET_API UCTGA_Respawn : public UGameplayAbility
{
    GENERATED_BODY()
public:
    UCTGA_Respawn();
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData) override;

    UPROPERTY(EditDefaultsOnly, Category="Respawn", meta=(ClampMin="0.1"))
    float FormDuration = 1.1f;
};
