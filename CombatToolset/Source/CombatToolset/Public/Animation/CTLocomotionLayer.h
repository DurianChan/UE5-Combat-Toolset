#pragma once

#include "Animation/AnimInstance.h"
#include "CTLocomotionLayer.generated.h"

UCLASS(Transient, Blueprintable)
class COMBATTOOLSET_API UCTLocomotionLayer : public UAnimInstance
{
    GENERATED_BODY()
public:
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;

    UPROPERTY(Transient, BlueprintReadOnly, Category="Locomotion")
    float GroundSpeed = 0.f;

    UPROPERTY(Transient, BlueprintReadOnly, Category="Locomotion")
    float Direction = 0.f;

    UPROPERTY(Transient, BlueprintReadOnly, Category="Locomotion")
    bool bBlocking = false;

    // Sample the full-body idle at the same point as the upper-body guard slot.
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Locomotion")
    TObjectPtr<UAnimMontage> GuardLoopMontage;

    UPROPERTY(Transient, BlueprintReadOnly, Category="Locomotion")
    float GuardIdleTime = 0.f;
};
