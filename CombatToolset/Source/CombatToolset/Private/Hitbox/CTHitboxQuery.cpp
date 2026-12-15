#include "Hitbox/CTHitboxQuery.h"

#include "CollisionShape.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"

namespace
{
TAutoConsoleVariable<int32> CVarCTHitboxDebug(TEXT("ct.Hitbox.Debug"), 0,
    TEXT("Draw hitbox queries. Red: settled, blue: client hit, orange: rejected report, yellow: filtered."));

void DrawShape(UWorld& World, const FVector& At, const FQuat& Rotation, const FCollisionShape& Shape, const FColor& Color)
{
    constexpr float Life = 0.35f;
    if (Shape.IsSphere())
    {
        DrawDebugSphere(&World, At, Shape.GetSphereRadius(), 10, Color, false, Life);
    }
    else if (Shape.IsCapsule())
    {
        DrawDebugCapsule(&World, At, Shape.GetCapsuleHalfHeight(), Shape.GetCapsuleRadius(), Rotation, Color, false, Life);
    }
    else if (Shape.IsBox())
    {
        DrawDebugBox(&World, At, Shape.GetBox(), Rotation, Color, false, Life);
    }
}

void FillContact(FHitResult& Hit, const FVector& Start)
{
    const AActor* Actor = Hit.GetActor();
    if (!Actor)
    {
        return;
    }
    Hit.ImpactPoint = Actor->GetActorLocation();
    FVector Closest;
    if (const auto* Component = Hit.GetComponent(); Component &&
        Component->GetClosestPointOnCollision(Start, Closest, Hit.BoneName) > 0.f)
    {
        Hit.ImpactPoint = Closest;
    }
    Hit.ImpactNormal = (Start - Hit.ImpactPoint).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    Hit.Normal = Hit.ImpactNormal;
}
}

FCollisionShape FCTHitShape::MakeCollisionShape() const
{
    const float SafeRadius = FMath::Max(0.1f, Radius);
    switch (Type)
    {
    case ECTHitShapeType::Line: return FCollisionShape();
    case ECTHitShapeType::Box: return FCollisionShape::MakeBox(HalfExtent.ComponentMax(FVector(0.1f)));
    case ECTHitShapeType::Capsule: return FCollisionShape::MakeCapsule(SafeRadius, FMath::Max(HalfHeight, SafeRadius));
    default: return FCollisionShape::MakeSphere(SafeRadius);
    }
}

float FCTHitShape::GetFalloffRadius(const FVector& LocalOffset) const
{
    const FCollisionShape Shape = MakeCollisionShape();
    if (Shape.IsBox())
    {
        const FVector Unit = LocalOffset.GetSafeNormal();
        const double Ratio = (Unit / FVector(Shape.GetBox())).GetAbsMax();
        return Ratio > UE_SMALL_NUMBER ? 1. / Ratio : Shape.GetBox().GetMax();
    }
    if (Shape.IsCapsule())
    {
        const FVector Unit = LocalOffset.GetSafeNormal();
        const float R = Shape.GetCapsuleRadius();
        const float H = Shape.GetCapsuleHalfHeight() - R;
        const float Horizontal = Unit.Size2D();
        if (Horizontal > UE_SMALL_NUMBER && R * FMath::Abs(Unit.Z) <= H * Horizontal)
        {
            return R / Horizontal;
        }
        return H * FMath::Abs(Unit.Z) + FMath::Sqrt(FMath::Max(0.f, R * R - H * H * Horizontal * Horizontal));
    }
    return FMath::Max(0.1f, Radius);
}

bool FCTHitRecords::Record(FCTHitContext& Context, const FCTHitPolicy& Policy, double Now, bool bOncePerFrame)
{
    Context.TargetRequirements = &Policy.TargetRequirements;
    if (!UCTHitLibrary::FindEligibleTarget(Context))
    {
        return false;
    }
    FCTHitRecord* Record = Targets.Find(Context.Target);
    if (Record)
    {
        if (Record->Count >= FMath::Max(1, Policy.MaxHitsPerTarget) ||
            (bOncePerFrame && Record->Frame == GFrameCounter) || Now + UE_KINDA_SMALL_NUMBER < Record->Time + Policy.RehitInterval)
        {
            return false;
        }
    }
    else
    {
        if (Policy.MaxTargets > 0 && Targets.Num() >= Policy.MaxTargets)
        {
            return false;
        }
        Record = &Targets.Add(Context.Target);
    }
    Context.HitCount = ++Record->Count;
    Record->Time = Now;
    Record->Frame = GFrameCounter;
    return true;
}

FCTHitRecords::EResult FCTHitRecords::TryHit(FCTHitContext Context, const FCTHitPolicy& Policy, double Now, bool bOncePerFrame)
{
    if (!Context.Payload || !Context.Payload->DamageSpec.IsValid() || !Record(Context, Policy, Now, bOncePerFrame))
    {
        return EResult::Filtered;
    }
    return UCTHitLibrary::ResolveHit(Context) ? EResult::Applied : EResult::Rejected;
}

void CTHitboxQuery::DebugRejected(UWorld& World, const FCTHitReport& Report, const TCHAR* Reason)
{
    if (CVarCTHitboxDebug.GetValueOnGameThread() != 0)
    {
        DrawDebugPoint(&World, Report.ImpactPoint, 15.f, FColor::Orange, false, 0.5f);
        DrawDebugString(&World, Report.ImpactPoint, Reason, nullptr, FColor::Orange, 0.5f);
        UE_LOG(LogTemp, Display, TEXT("CT Hitbox report rejected: %s (%s -> %s)"),
            Reason, *GetNameSafe(Report.Attacker), *GetNameSafe(Report.Target));
    }
}

void CTHitboxQuery::GetOwnedAttachments(const AActor& Source, TArray<AActor*>& Out)
{
    Source.GetAttachedActors(Out, true, true);
    // Foreign widgets and effects can attach to a combatant without transferring ownership.
    Out.RemoveAllSwap([&Source](AActor* Actor) { return !UCTHitLibrary::IsOwnedBy(Actor, &Source); });
}

bool CTHitboxQuery::IsServer(const AActor* Actor)
{
    return IsValid(Actor) && Actor->HasAuthority() && Actor->GetNetMode() != NM_Client &&
        Actor->GetWorld() && Actor->GetWorld()->IsGameWorld();
}

USkeletalMeshComponent* CTHitboxQuery::FindMesh(const AActor* Actor)
{
    if (const auto* Character = Cast<ACharacter>(Actor))
    {
        return Character->GetMesh();
    }
    return Actor ? Actor->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
}

FHitResult CTHitboxQuery::FromOverlap(const FOverlapResult& Overlap, const FVector& Start)
{
    FHitResult Hit(Overlap.GetActor(), Overlap.GetComponent(), Start, FVector::ZeroVector);
    Hit.Location = Hit.TraceStart = Hit.TraceEnd = Start;
    Hit.bStartPenetrating = true;
    if (const auto* Mesh = Cast<USkeletalMeshComponent>(Overlap.GetComponent()))
    {
        Hit.BoneName = Mesh->FindClosestBone(Start);
    }
    FillContact(Hit, Start);
    return Hit;
}

void CTHitboxQuery::Sweep(UWorld& World, const FVector& Start, const FVector& End, const FQuat& Rotation,
    const FCTHitShape& Shape, ECollisionChannel Channel, const FCollisionQueryParams& Params, TArray<FHitResult>& Hits)
{
    const FCollisionShape Collision = Shape.MakeCollisionShape();
    Hits.Reset();
    if (Shape.Type == ECTHitShapeType::Line)
    {
        // UE raycasts discard touch-only results. Use a sub-millimetre sweep to keep CTHitbox overlaps.
        World.SweepMultiByChannel(Hits, Start, End, Rotation, Channel, FCollisionShape::MakeSphere(0.05f), Params);
    }
    else
    {
        World.SweepMultiByChannel(Hits, Start, End, Rotation, Channel, Collision, Params);
    }
    if (Hits.IsEmpty() && Start.Equals(End) && !Collision.IsLine())
    {
        TArray<FOverlapResult> Overlaps;
        World.OverlapMultiByChannel(Overlaps, Start, Rotation, Channel, Collision, Params);
        for (const auto& Overlap : Overlaps)
        {
            Hits.Add(FromOverlap(Overlap, Start));
        }
    }
    for (FHitResult& Hit : Hits)
    {
        if (Hit.bStartPenetrating)
        {
            FillContact(Hit, Start);
        }
    }
    if (CVarCTHitboxDebug.GetValueOnGameThread() != 0)
    {
        const FColor Color = Hits.IsEmpty() ? FColor::Green : FColor::Yellow;
        DrawDebugLine(&World, Start, End, Color, false, 0.35f);
        DrawShape(World, End, Rotation, Collision, Color);
    }
}

void CTHitboxQuery::DebugResult(UWorld& World, const FHitResult& Hit, FCTHitRecords::EResult Result)
{
    if (CVarCTHitboxDebug.GetValueOnGameThread() != 0)
    {
        const FColor Color = Result == FCTHitRecords::EResult::Applied ? (World.GetNetMode() == NM_Client ? FColor::Blue : FColor::Red) : FColor::Yellow;
        if (Result == FCTHitRecords::EResult::Applied && !Hit.TraceStart.Equals(Hit.TraceEnd))
        {
            DrawDebugLine(&World, Hit.TraceStart, Hit.TraceEnd, Color, false, 0.35f, 1, 1.f);
        }
        DrawDebugPoint(&World, Hit.ImpactPoint, 12.f, Color, false, 0.35f);
    }
}

bool CTHitboxQuery::MakeAreaTransform(const AActor& Origin, const FCTAreaQuery& Area, const FVector& TargetLocation,
    FTransform& Out)
{
    Out = Origin.GetActorTransform();
    if (Area.Origin == ECTAreaOrigin::Socket)
    {
        const auto* Mesh = FindMesh(&Origin);
        if (!Mesh || Area.Socket.IsNone() || !Mesh->DoesSocketExist(Area.Socket))
        {
            return false;
        }
        Out = Mesh->GetSocketTransform(Area.Socket);
    }
    else if (Area.Origin == ECTAreaOrigin::TargetLocation)
    {
        Out.SetLocation(TargetLocation);
    }
    FVector Location = Out.TransformPositionNoScale(Area.Offset);
    if (Area.bProjectToGround)
    {
        FHitResult Ground;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(CTHitboxGround), false, &Origin);
        TArray<AActor*> Attached;
        GetOwnedAttachments(Origin, Attached);
        Params.AddIgnoredActors(Attached);
        if (!Origin.GetWorld()->LineTraceSingleByChannel(Ground, Location + FVector(0, 0, 50),
            Location - FVector(0, 0, 10000), ECC_Visibility, Params))
        {
            return false;
        }
        Location = Ground.ImpactPoint;
    }
    Out.SetLocation(Location);
    Out.SetScale3D(FVector::OneVector);
    return true;
}

void CTHitboxQuery::FindAreaHits(UWorld& World, AActor* Attacker, AActor* Detector, const FTransform& Center,
    ECollisionChannel Channel, const FCTAreaQuery& Area, TFunctionRef<void(const FHitResult&, float)> OnCandidate)
{
    if (Area.Shape.Type == ECTHitShapeType::Line)
    {
        return;
    }
    const FVector Location = Center.GetLocation();
    const FCollisionShape Shape = Area.Shape.MakeCollisionShape();
    FCollisionQueryParams Params(SCENE_QUERY_STAT(CTArea), false, Attacker);
    Params.AddIgnoredActor(Detector);
    TArray<AActor*> Attached;
    if (Attacker)
    {
        GetOwnedAttachments(*Attacker, Attached);
        Params.AddIgnoredActors(Attached);
    }
    TArray<FOverlapResult> Overlaps;
    World.OverlapMultiByChannel(Overlaps, Location, Center.GetRotation(), Channel, Shape, Params);
    if (CVarCTHitboxDebug.GetValueOnGameThread() != 0)
    {
        DrawShape(World, Location, Center.GetRotation(), Shape, Overlaps.IsEmpty() ? FColor::Green : FColor::Yellow);
    }

    TSet<TWeakObjectPtr<AActor>> Seen;
    TArray<FHitResult> Candidates;
    for (const FOverlapResult& Overlap : Overlaps)
    {
        AActor* Target = Overlap.GetActor();
        if (IsValid(Target) && !Seen.Contains(Target))
        {
            Seen.Add(Target);
            Candidates.Add(FromOverlap(Overlap, Location));
        }
    }
    Candidates.StableSort([&Location](const FHitResult& A, const FHitResult& B)
    {
        return FVector::DistSquared(A.ImpactPoint, Location) < FVector::DistSquared(B.ImpactPoint, Location);
    });
    const float Cone = FMath::Clamp(Area.ConeAngle, 0.f, 360.f);
    const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(Cone * 0.5f));
    for (const FHitResult& Hit : Candidates)
    {
        if ((Detector && !IsValid(Detector)) || !IsValid(Hit.GetActor()))
        {
            continue;
        }
        const FVector TargetLocation = Hit.GetActor()->GetActorLocation();
        const FVector LocalOffset = Center.InverseTransformPositionNoScale(TargetLocation);
        const FVector PlanarDirection = LocalOffset.GetSafeNormal2D();
        if (Cone < 360.f && !PlanarDirection.IsNearlyZero() && PlanarDirection.X < CosHalfAngle - UE_KINDA_SMALL_NUMBER)
        {
            DebugResult(World, Hit, FCTHitRecords::EResult::Filtered);
            continue;
        }
        FHitResult Obstacle;
        if (Area.bRequireLineOfSight && World.LineTraceSingleByChannel(Obstacle, Location, TargetLocation, ECC_Visibility, Params) &&
            !UCTHitLibrary::IsOwnedBy(Obstacle.GetActor(), Hit.GetActor()))
        {
            DebugResult(World, Hit, FCTHitRecords::EResult::Filtered);
            continue;
        }
        const float Falloff = Area.Falloff ? Area.Falloff->GetFloatValue(FMath::Clamp(
            LocalOffset.Size() / Area.Shape.GetFalloffRadius(LocalOffset), 0., 1.)) : 1.f;
        OnCandidate(Hit, Falloff);
    }
}

int32 CTHitboxQuery::ApplyArea(UWorld& World, AActor* Attacker, AActor* Detector, const FTransform& Center,
    ECollisionChannel Channel, const FCTAreaQuery& Area, const FCTHitPayload& Payload, FCTHitRecords& Records,
    TOptional<FGenericTeamId> AttackerTeam, TFunctionRef<void(const FHitResult&)> OnHit)
{
    int32 Applied = 0;
    if (World.GetNetMode() == NM_Client || !Payload.DamageSpec.IsValid())
    {
        return Applied;
    }
    FindAreaHits(World, Attacker, Detector, Center, Channel, Area, [&](const FHitResult& Hit, float Falloff)
    {
        FCTHitContext Context{Attacker, Hit.GetActor(), Hit, &Payload, 1, Falloff};
        Context.SourceLocation = Center.GetLocation();
        Context.Detector = Detector;
        Context.AttackerTeam = AttackerTeam;
        const auto Result = Records.TryHit(Context, Area.Policy, World.GetTimeSeconds());
        if (Result == FCTHitRecords::EResult::Applied)
        {
            ++Applied;
            OnHit(Hit);
        }
        DebugResult(World, Hit, Result);
    });
    return Applied;
}
