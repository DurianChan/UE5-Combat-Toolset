#include "LockOn/CTRootMotionModifier_AttackWarp.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "LockOn/CTLockOnLibrary.h"
#include "MotionWarpingAdapter.h"
#include "MotionWarpingComponent.h"

UCTAnimNotifyState_AttackWarp::UCTAnimNotifyState_AttackWarp(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<UCTRootMotionModifier_AttackWarp>(TEXT("RootMotionModifier_SkewWarp")))
{
}

#if WITH_EDITOR
void UCTAnimNotifyState_AttackWarp::ValidateAssociatedAssets()
{
    if (RootMotionModifier && RootMotionModifier->IsA<UCTRootMotionModifier_AttackWarp>())
    {
        // CT resolves the target dynamically or uses movement input without a registered warp target.
        return;
    }
    Super::ValidateAssociatedAssets();
}
#endif

UCTRootMotionModifier_AttackWarp::UCTRootMotionModifier_AttackWarp(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    RotationType = EMotionWarpRotationType::Facing;
    MaxSpeedClampRatio = 2.5f;
    bIgnoreZAxis = true;
    bWarpToFeetLocation = true;
}

bool UCTRootMotionModifier_AttackWarp::ResolveSnapEndpoint(FVector Owner, FVector Target, FVector OriginalEnd,
    double Stop, double MaxSnap, FVector& Endpoint)
{
    FVector Desired = Target + (Owner - Target).GetSafeNormal2D() * Stop;
    Desired.Z = OriginalEnd.Z;
    const FVector Correction = Desired - OriginalEnd;
    Endpoint = OriginalEnd + Correction.GetClampedToMaxSize2D(MaxSnap);
    return Correction.SizeSquared2D() <= FMath::Square(MaxSnap * 2.0);
}

ECTAttackWarpMode UCTRootMotionModifier_AttackWarp::SelectMode(const AActor* Target, FVector Input, bool bAllowInput)
{
    if (IsValid(Target))
    {
        return ECTAttackWarpMode::Target;
    }
    return bAllowInput && Input.SizeSquared2D() > FMath::Square(0.1)
        ? ECTAttackWarpMode::InputDirection : ECTAttackWarpMode::None;
}

FTransform UCTRootMotionModifier_AttackWarp::Straighten(FTransform Motion, FQuat VisualRotation, bool bTranslation, bool bYaw)
{
    if (bTranslation)
    {
        FVector ActorLocalDelta = VisualRotation.RotateVector(Motion.GetTranslation());
        ActorLocalDelta.Y = 0.0;
        Motion.SetTranslation(VisualRotation.UnrotateVector(ActorLocalDelta));
    }
    if (bYaw)
    {
        FRotator ActorLocalRotation = (VisualRotation * Motion.GetRotation() * VisualRotation.Inverse()).Rotator();
        ActorLocalRotation.Yaw = 0.0;
        Motion.SetRotation(VisualRotation.Inverse() * ActorLocalRotation.Quaternion() * VisualRotation);
    }
    return Motion;
}

void UCTRootMotionModifier_AttackWarp::Update(const FMotionWarpingUpdateContext& Context)
{
    // Base playback bookkeeping works for local prediction and saved-move replay.
    // The Warp update expects a replicated named target, which this modifier does not use.
    URootMotionModifier::Update(Context);
    if (GetState() != ERootMotionModifierState::Active)
    {
        return;
    }

    AActor* Owner = GetActorOwner();
    const auto* Adapter = GetOwnerAdapter();
    bWarpTranslation = false;
    bWarpRotation = false;
    if (Phase == ECTAttackWarpPhase::Recovery || !Owner || !Adapter)
    {
        return;
    }

    if (!bInitializedWindow)
    {
        bInitializedWindow = true;
        WindowTarget = UCTLockOnLibrary::GetAttackTarget(Owner);
        const auto* Character = Cast<ACharacter>(Owner);
        const auto* Movement = Character ? Character->GetCharacterMovement() : nullptr;
        const FVector Acceleration = Movement ? Movement->GetCurrentAcceleration() : FVector::ZeroVector;
        Mode = SelectMode(WindowTarget.Get(), Acceleration, bAllowInputDirection);
        InputDirection = Acceleration.GetSafeNormal2D();
        const FTransform RootMotion = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(GetAnimation(), PreviousPosition, EndTime);
        const FQuat VisualRotation = Owner->GetActorQuat() * Adapter->GetBaseVisualRotationOffset();
        OriginalEndpoint = Owner->GetActorLocation() + VisualRotation.RotateVector(RootMotion.GetTranslation());
    }

    const FVector OwnerLocation = Owner->GetActorLocation();
    FVector Endpoint = OwnerLocation;
    FVector Facing = InputDirection;
    if (Mode == ECTAttackWarpMode::Target)
    {
        AActor* Target = WindowTarget.Get();
        if (!UCTLockOnLibrary::IsEligibleTarget(Owner, Target))
        {
            return;
        }
        const FVector TargetLocation = Target->GetActorLocation();
        Facing = (TargetLocation - OwnerLocation).GetSafeNormal2D();
        bWarpTranslation = ResolveSnapEndpoint(OwnerLocation, TargetLocation, OriginalEndpoint,
            StopDistance, MaxSnapDistance, Endpoint);
        // A stationary window cannot acquire horizontal speed under a ratio cap.
        bWarpTranslation &= MaxSpeedClampRatio <= 0.f || !TotalRootMotionWithinWindow.GetTranslation().IsNearlyZero();
    }
    else if (Mode != ECTAttackWarpMode::InputDirection)
    {
        return;
    }

    const FVector ToEndpoint = (Endpoint - OwnerLocation).GetSafeNormal2D();
    bWarpRotation = !Facing.IsNearlyZero();
    RotationType = Mode == ECTAttackWarpMode::Target && !ToEndpoint.IsNearlyZero()
        ? EMotionWarpRotationType::Facing : EMotionWarpRotationType::Default;
    // Facing uses the translation endpoint. Correct for it when the stop point lies behind the attacker.
    RotationOffset = RotationType == EMotionWarpRotationType::Facing
        ? Facing.ToOrientationQuat() * ToEndpoint.ToOrientationQuat().Inverse() : FQuat::Identity;
    const FTransform Transform(Facing.ToOrientationQuat(), Endpoint);
    if (!CachedTargetTransform.Equals(Transform))
    {
        CachedTargetTransform = Transform;
        OnTargetTransformChanged();
    }
}

FTransform UCTRootMotionModifier_AttackWarp::ProcessRootMotion(const FTransform& InRootMotion, float DeltaSeconds)
{
    if (Phase == ECTAttackWarpPhase::Approach && Mode == ECTAttackWarpMode::Target)
    {
        return Super::ProcessRootMotion(InRootMotion, DeltaSeconds);
    }
    const auto* Adapter = GetOwnerAdapter();
    if (!Adapter)
    {
        return InRootMotion;
    }
    // Keep any part of the frame beyond this window in its original form.
    const bool bCrossesEnd = CurrentPosition > EndTime;
    const FTransform Extra = bCrossesEnd
        ? UMotionWarpingUtilities::ExtractRootMotionFromAnimation(GetAnimation(), EndTime, CurrentPosition)
        : FTransform::Identity;
    FTransform Motion = Straighten(Extra.Inverse() * InRootMotion, Adapter->GetBaseVisualRotationOffset(),
        bStraightenTranslation, bStraightenYaw);
    if (bWarpRotation)
    {
        const FTransform Delta = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(GetAnimation(), PreviousPosition,
            FMath::Min(CurrentPosition, EndTime));
        const FTransform Remaining = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(GetAnimation(), PreviousPosition, EndTime);
        Motion.SetRotation(WarpRotation(Delta, Remaining, DeltaSeconds));
    }
    return Extra * Motion;
}
