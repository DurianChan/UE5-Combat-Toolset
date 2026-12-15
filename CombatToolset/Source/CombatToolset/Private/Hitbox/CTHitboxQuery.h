#pragma once

#include "Hitbox/CTHitLibrary.h"
#include "CollisionQueryParams.h"

class USkeletalMeshComponent;

struct FCTHitRecord
{
    int32 Count = 0;
    double Time = 0;
    uint64 Frame = 0;
};

struct FCTHitRecords
{
    bool bUsedHitStop = false;
    enum class EResult { Filtered, Rejected, Applied };
    // Record attempts that reached GAS, including rejected effects, before dispatching events.
    bool Record(FCTHitContext& Context, const FCTHitPolicy& Policy, double Now, bool bOncePerFrame = false);
    EResult TryHit(FCTHitContext Context, const FCTHitPolicy& Policy, double Now, bool bOncePerFrame = false);
private:
    TMap<TWeakObjectPtr<AActor>, FCTHitRecord> Targets;
};

namespace CTHitboxQuery
{
    void DebugRejected(UWorld& World, const FCTHitReport& Report, const TCHAR* Reason);
    void GetOwnedAttachments(const AActor& Source, TArray<AActor*>& Out);
    bool IsServer(const AActor* Actor);
    USkeletalMeshComponent* FindMesh(const AActor* Actor);
    void Sweep(UWorld& World, const FVector& Start, const FVector& End, const FQuat& Rotation,
        const FCTHitShape& Shape, ECollisionChannel Channel, const FCollisionQueryParams& Params, TArray<FHitResult>& Hits);
    FHitResult FromOverlap(const FOverlapResult& Overlap, const FVector& Start);
    void DebugResult(UWorld& World, const FHitResult& Hit, FCTHitRecords::EResult Result);
    bool MakeAreaTransform(const AActor& Origin, const FCTAreaQuery& Area, const FVector& TargetLocation,
        FTransform& Out);
    void FindAreaHits(UWorld& World, AActor* Attacker, AActor* Detector, const FTransform& Center,
        ECollisionChannel Channel, const FCTAreaQuery& Area, TFunctionRef<void(const FHitResult&, float)> OnCandidate);
    int32 ApplyArea(UWorld& World, AActor* Attacker, AActor* Detector, const FTransform& Center,
        ECollisionChannel Channel, const FCTAreaQuery& Area, const FCTHitPayload& Payload, FCTHitRecords& Records,
        TOptional<FGenericTeamId> AttackerTeam = {}, TFunctionRef<void(const FHitResult&)> OnHit = [](const FHitResult&) {});
}
