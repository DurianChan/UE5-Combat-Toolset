#include "Animation/CTLocomotionLayer.h"
#include "GameFramework/Actor.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "CTGameplayTags.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Pawn.h"
#include "Hitbox/CTHitLibrary.h"
#include "LockOn/CTLockOnComponent.h"

void UCTLocomotionLayer::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);
    const AActor* Owner = GetOwningActor();
    const auto* ASC = UCTHitLibrary::FindAbilitySystem(Owner);
    bBlocking = ASC && ASC->HasMatchingGameplayTag(CTGameplayTags::Blocking);
    // Update even while moving so stopping mid-loop does not restart the legs.
    GuardIdleTime = 0.f;
    if (bBlocking && GuardLoopMontage && !GuardLoopMontage->SlotAnimTracks.IsEmpty())
    {
        const auto* Mesh = GetSkelMeshComponent();
        const auto* Host = Mesh ? Mesh->GetAnimInstance() : nullptr;
        const auto* Hold = Host ? Host->GetActiveInstanceForMontage(GuardLoopMontage) : nullptr;
        if (Hold)
        {
            const auto& Track = GuardLoopMontage->SlotAnimTracks[0].AnimTrack;
            if (const auto* Segment = Track.GetSegmentAtTime(Hold->GetPosition()))
            {
                GuardIdleTime = Segment->ConvertTrackPosToAnimPos(Hold->GetPosition());
            }
        }
    }

    const FVector Velocity = Owner ? Owner->GetVelocity() : FVector::ZeroVector;
    GroundSpeed = Velocity.Size2D();
    Direction = 0.f;
    // Free movement rotates the character toward input. During a turn the velocity
    // can still point sideways or backward, but the gait must remain forward.
    if (!Owner || GroundSpeed <= KINDA_SMALL_NUMBER) return;

    const APawn* Pawn = Cast<APawn>(Owner);
    // Local lock changes precede the replicated tag, including on unlock.
    const auto* LocalLock = Pawn && Pawn->IsLocallyControlled()
        ? Pawn->FindComponentByClass<UCTLockOnComponent>() : nullptr;
    const bool bLocked = LocalLock ? LocalLock->IsLockedOn()
        : ASC && ASC->HasMatchingGameplayTag(CTGameplayTags::LockOn);
    const bool bCircling = ASC && ASC->HasMatchingGameplayTag(CTGameplayTags::AICircling);
    if (bBlocking || bLocked || bCircling)
    {
        const FVector Local = FRotator(0, Owner->GetActorRotation().Yaw, 0).UnrotateVector(Velocity);
        Direction = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));
    }
}
