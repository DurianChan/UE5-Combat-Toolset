#pragma once

#include "AnimNotifyState_MotionWarping.h"
#include "RootMotionModifier_SkewWarp.h"
#include "CTRootMotionModifier_AttackWarp.generated.h"

UENUM(BlueprintType)
enum class ECTAttackWarpPhase : uint8 { Approach, Recovery };

enum class ECTAttackWarpMode : uint8 { None, Target, InputDirection };

UCLASS(meta=(DisplayName="CT Attack Warp"))
class COMBATTOOLSET_API UCTRootMotionModifier_AttackWarp : public URootMotionModifier_SkewWarp
{
    GENERATED_BODY()

public:
    explicit UCTRootMotionModifier_AttackWarp(const FObjectInitializer& ObjectInitializer);

    UPROPERTY(EditAnywhere, Category="Attack Warp")
    ECTAttackWarpPhase Phase = ECTAttackWarpPhase::Approach;
    UPROPERTY(EditAnywhere, Category="Attack Warp", meta=(ClampMin="0"))
    float StopDistance = 110.f;
    UPROPERTY(EditAnywhere, Category="Attack Warp", meta=(ClampMin="0"))
    float MaxSnapDistance = 150.f;
    UPROPERTY(EditAnywhere, Category="Attack Warp")
    bool bAllowInputDirection = true;
    UPROPERTY(EditAnywhere, Category="Attack Warp")
    bool bStraightenTranslation = false;
    UPROPERTY(EditAnywhere, Category="Attack Warp")
    bool bStraightenYaw = false;

    virtual void Update(const FMotionWarpingUpdateContext& Context) override;
    virtual FTransform ProcessRootMotion(const FTransform& InRootMotion, float DeltaSeconds) override;

    static bool ResolveSnapEndpoint(FVector Owner, FVector Target, FVector OriginalEnd, double Stop, double MaxSnap,
        FVector& Endpoint);
    static ECTAttackWarpMode SelectMode(const AActor* Target, FVector Input, bool bAllowInput);
    static FTransform Straighten(FTransform Motion, FQuat VisualRotation, bool bTranslation, bool bYaw);

private:
    ECTAttackWarpMode Mode = ECTAttackWarpMode::None;
    TWeakObjectPtr<AActor> WindowTarget;
    FVector OriginalEndpoint = FVector::ZeroVector;
    FVector InputDirection = FVector::ZeroVector;
    bool bInitializedWindow = false;
};

UCLASS(meta=(DisplayName="CT Attack Warp Window"))
class COMBATTOOLSET_API UCTAnimNotifyState_AttackWarp : public UAnimNotifyState_MotionWarping
{
    GENERATED_BODY()

public:
    explicit UCTAnimNotifyState_AttackWarp(const FObjectInitializer& ObjectInitializer);

#if WITH_EDITOR
    virtual void ValidateAssociatedAssets() override;
#endif
};
