#pragma once

#include "Hitbox/CTHitboxQuery.h"
#include "Subsystems/WorldSubsystem.h"
#include "CTHitReports.generated.h"

USTRUCT()
struct FCTReportSource
{
    GENERATED_BODY()

    UPROPERTY()
    FCTHitPayload Payload;
    UPROPERTY()
    TWeakObjectPtr<AActor> Attacker;
    UPROPERTY()
    TWeakObjectPtr<AActor> Actor;
    UPROPERTY()
    TWeakObjectPtr<UAnimSequenceBase> Animation;
    ECTHitSourceType Type = ECTHitSourceType::MeleeWindow;
    FCTHitPolicy Policy;
    FCTHitPolicy ImpactPolicy;
    FCTHitRecords ImpactRecords;
    FGenericTeamId Team = FGenericTeamId::NoTeam;
    int32 PierceLimit = 0;
    int32 Impacts = 0;
    bool bTracksPiercing = false;
    bool bPlayerProjectile = false;
    bool bHasImpactArea = false;
    int32 ClientSequence = INDEX_NONE;
    FCTHitRecords Records;
    TMap<TWeakObjectPtr<AActor>, TSet<int64>> AcceptedContacts;
    FVector Location = FVector::ZeroVector;
    int32 Playback = INDEX_NONE;
    int32 Sequence = 0;
    double ExpiresAt = TNumericLimits<double>::Max();
};

USTRUCT()
struct FCTPendingHitReport
{
    GENERATED_BODY()

    UPROPERTY()
    FCTHitReport Hit;
    UPROPERTY()
    TWeakObjectPtr<APawn> Reporter;
    double ExpiresAt = 0.;
};

UCLASS()
class UCTHitReports : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    uint64 Register(FCTReportSource Source);
    void Close(uint64 Id, TOptional<FVector> FinalLocation = {});
    int32 NextProjectileSequence(AActor* Attacker, int32 HitIndex);
    void Receive(APawn* Reporter, const FCTHitReport& Report);
    bool HasPendingVictimHit(const AActor* Victim) const;
    FCTHitRecords::EResult Confirm(FCTHitContext Context, const FCTHitPolicy& Policy, FCTHitRecords& LocalRecords,
        const FCTHitData& HitData, FCTHitReport Report, uint64 Source, bool bOncePerFrame);
    virtual void Tick(float DeltaTime) override;
    virtual bool IsTickable() const override;
    virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UCTHitReports, STATGROUP_Tickables); }

private:
    bool Process(const FCTPendingHitReport& Pending);
    UPROPERTY()
    TMap<uint64, FCTReportSource> Sources;
    UPROPERTY()
    TArray<FCTPendingHitReport> Pending;
    uint64 NextSource = 0;
    TMap<TWeakObjectPtr<AActor>, TMap<int32, int32>> ProjectileSequences;
};
