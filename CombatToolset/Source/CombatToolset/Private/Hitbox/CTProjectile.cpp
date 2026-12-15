#include "Hitbox/CTProjectile.h"

#include "AbilitySystemGlobals.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameplayCueManager.h"
#include "Hitbox/CTHitboxQuery.h"
#include "Hitbox/CTHitReports.h"
#include "Net/UnrealNetwork.h"

bool UCTProjectileMovementComponent::MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& NewRotation,
    bool bSweep, FHitResult* OutHit, ETeleportType Teleport)
{
    const FVector Start = UpdatedComponent ? UpdatedComponent->GetComponentLocation() : FVector::ZeroVector;
    const bool bMoved = Super::MoveUpdatedComponentImpl(Delta, NewRotation, bSweep, OutHit, Teleport);
    if (bSweep && UpdatedComponent)
    {
        if (auto* Projectile = Cast<ACTProjectile>(GetOwner()); Projectile && (CTHitboxQuery::IsServer(Projectile) || Projectile->bLocalProjectile))
        {
            Projectile->SweepTargets(Start, UpdatedComponent->GetComponentLocation());
        }
    }
    return bMoved;
}

ACTProjectile::ACTProjectile()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    bReplicates = true;
    SetReplicateMovement(true);
    Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
    SetRootComponent(Collision);
    Collision->InitSphereRadius(8.f);
    Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Collision->SetCollisionObjectType(ECC_WorldDynamic);
    Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
    Collision->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
    Collision->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
    Collision->SetCollisionResponseToChannel(CTHitboxChannel, ECR_Overlap);
    Collision->SetGenerateOverlapEvents(false);

    Movement = CreateDefaultSubobject<UCTProjectileMovementComponent>(TEXT("Movement"));
    Movement->SetUpdatedComponent(Collision);
    Movement->InitialSpeed = 3000.f;
    Movement->Velocity = FVector::ForwardVector;
    Movement->bRotationFollowsVelocity = true;
    Movement->bSweepCollision = true;
    Movement->ProjectileGravityScale = 0.f;
}

ACTProjectile* ACTProjectile::SpawnProjectile(AActor* Attacker, TSubclassOf<ACTProjectile> Class,
    const FTransform& Transform, const FCTHitPayload& Payload, const FCTHitPolicy& Policy)
{
    return SpawnInternal(Attacker, Class, Transform, Payload, Policy, false, false);
}

ACTProjectile* ACTProjectile::SpawnReplicatedCounterpart(AActor* Attacker, TSubclassOf<ACTProjectile> Class,
    const FTransform& Transform, const FCTHitPayload& Payload, const FCTHitPolicy& Policy)
{
    return SpawnInternal(Attacker, Class, Transform, Payload, Policy, false, true);
}

ACTProjectile* ACTProjectile::SpawnPredictedProjectile(AActor* Attacker, TSubclassOf<ACTProjectile> Class,
    const FTransform& Transform, const FCTHitPayload& Payload, const FCTHitPolicy& Policy)
{
    return SpawnInternal(Attacker, Class, Transform, Payload, Policy, true, false);
}

ACTProjectile* ACTProjectile::SpawnInternal(AActor* Attacker, TSubclassOf<ACTProjectile> Class,
    const FTransform& Transform, const FCTHitPayload& Payload, const FCTHitPolicy& Policy, bool bLocal, bool bHasPredictedCopy)
{
    const auto* Pawn = Cast<APawn>(Attacker);
    const bool bServer = CTHitboxQuery::IsServer(Attacker);
    if (!Class || (bLocal ? (bServer || !Pawn || !Pawn->IsLocallyControlled() || UCTHitLibrary::IsHostOnly()) :
        (!bServer || !Payload.DamageSpec.IsValid())))
    {
        return nullptr;
    }
    auto* Projectile = Attacker->GetWorld()->SpawnActorDeferred<ACTProjectile>(Class, Transform, Attacker, Cast<APawn>(Attacker),
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (Projectile)
    {
        Projectile->Payload = Payload;
        Projectile->LaunchLocation = Transform.GetLocation();
        Projectile->HitIndex = Payload.HitIndex;
        Projectile->Presentation.SetFrom(Payload);
        Projectile->bLocalProjectile = bLocal;
        Projectile->bRemoteOwner = bHasPredictedCopy && bServer && Pawn && Pawn->IsPlayerControlled() && !Pawn->IsLocallyControlled();
        if (bLocal)
        {
            Projectile->SetReplicates(false);
            Projectile->SetReplicateMovement(false);
        }
        if (bLocal || Projectile->bRemoteOwner)
        {
            Projectile->FireSequence = Attacker->GetWorld()->GetSubsystem<UCTHitReports>()->NextProjectileSequence(Attacker, Payload.HitIndex);
        }
        Projectile->Payload.SourceObject = Projectile;
        Projectile->Attacker = Attacker;
        Projectile->Team = UCTHitLibrary::GetTeam(Attacker);
        Projectile->Policy = Policy;
        Projectile->FinishSpawning(Transform);
    }
    return Projectile;
}

void ACTProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(ACTProjectile, Policy, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTProjectile, Team, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTProjectile, Presentation, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTProjectile, ReportSource, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTProjectile, HitIndex, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTProjectile, LaunchLocation, COND_InitialOnly);
}

bool ACTProjectile::IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const
{
    const APawn* Pawn = GetInstigator();
    return (UCTHitLibrary::IsHostOnly() || !bRemoteOwner || !Pawn ||
        RealViewer != Pawn->GetController()) &&
        Super::IsNetRelevantFor(RealViewer, ViewTarget, SrcLocation);
}

void ACTProjectile::BeginPlay()
{
    const bool bServer = CTHitboxQuery::IsServer(this);
    if (!bServer && !bLocalProjectile)
    {
        Movement->Deactivate();
        Movement->bSimulationEnabled = false;
        Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
    Super::BeginPlay();
    Records = MakeShared<FCTHitRecords>();
    if (!bServer && !bLocalProjectile)
    {
        Attacker = GetOwner();
        PreviousLocation = LaunchLocation;
        SetActorTickEnabled(true);
        return;
    }
    if (bServer && !Payload.DamageSpec.IsValid())
    {
        Destroy();
        return;
    }
    if (bServer)
    {
        FCTReportSource Source;
        Source.Attacker = Attacker;
        Source.Actor = this;
        Source.Type = ECTHitSourceType::Projectile;
        Source.Payload = Payload;
        Source.Policy = Policy;
        Source.ImpactPolicy = ImpactArea.Policy;
        Source.bHasImpactArea = bUseImpactArea;
        Source.Team = Team;
        Source.Sequence = FireSequence;
        Source.bPlayerProjectile = bRemoteOwner;
        Source.PierceLimit = 1 + FMath::Clamp(PierceCount, 0, MAX_int32 - 1);
        Source.bTracksPiercing = true;
        Source.Location = GetActorLocation();
        ReportSource = GetWorld()->GetSubsystem<UCTHitReports>()->Register(MoveTemp(Source));
    }
    if (AActor* Source = Attacker.Get())
    {
        Collision->IgnoreActorWhenMoving(Source, true);
        TArray<AActor*> Attached;
        CTHitboxQuery::GetOwnedAttachments(*Source, Attached);
        for (AActor* Actor : Attached)
        {
            Collision->IgnoreActorWhenMoving(Actor, true);
        }
    }
    Movement->OnProjectileStop.AddDynamic(this, &ThisClass::OnStopped);
    SetLifeSpan(FMath::Max(0.01f, Lifetime));
}

void ACTProjectile::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const FVector Current = GetActorLocation();
    if (UCTHitLibrary::ShouldDetect(Attacker.IsValid() ? Attacker.Get() : GetInstigator(), this))
    {
        SweepTargets(PreviousLocation, Current);
    }
    PreviousLocation = Current;
}

void ACTProjectile::EndPlay(const EEndPlayReason::Type Reason)
{
    if (CTHitboxQuery::IsServer(this))
    {
        GetWorld()->GetSubsystem<UCTHitReports>()->Close(ReportSource, GetActorLocation());
    }
    Super::EndPlay(Reason);
}

void ACTProjectile::ConsumeContact()
{
    if (++ImpactCount <= FMath::Max(0, PierceCount))
    {
        return;
    }
    if (CTHitboxQuery::IsServer(this) || bLocalProjectile)
    {
        Movement->SetUpdatedComponent(nullptr);
        Destroy();
    }
    else
    {
        bLocallySpent = true;
        SetActorHiddenInGame(true);
        SetActorTickEnabled(false);
    }
}

void ACTProjectile::SweepTargets(const FVector& Start, const FVector& End)
{
    if (!Records || !IsValid(this) || bLocallySpent)
    {
        return;
    }
    TArray<FHitResult> Hits;
    AActor* Source = Attacker.IsValid() ? Attacker.Get() : GetInstigator();
    FCollisionQueryParams Params(SCENE_QUERY_STAT(CTProjectile), false, this);
    Params.AddIgnoredActor(Source);
    FCTHitShape Shape;
    Shape.Radius = Collision->GetScaledSphereRadius();
    CTHitboxQuery::Sweep(*GetWorld(), Start, End, FQuat::Identity, Shape, TraceChannel, Params, Hits);
    Hits.StableSort([](const FHitResult& A, const FHitResult& B) { return A.Time < B.Time; });
    auto* Reports = GetWorld()->GetSubsystem<UCTHitReports>();
    FCTHitReport Report;
    Report.SourceType = ECTHitSourceType::Projectile;
    const bool bServer = CTHitboxQuery::IsServer(this);
    Report.SourceActor = bLocalProjectile ? nullptr : this;
    Report.SourceSerial = ReportSource;
    Report.Sequence = FireSequence;
    Report.HitIndex = HitIndex;
    const auto HitData = Presentation.MakeHitData();
    for (const FHitResult& Hit : Hits)
    {
        FCTHitContext Context{Source, Hit.GetActor(), Hit, &Payload};
        Context.Detector = this;
        Context.AttackerTeam = Team;
        Context.SourceLocation = FMath::Lerp(Start, End, Hit.Time);
        const auto Result = Reports->Confirm(Context, Policy, *Records, HitData, Report, bServer ? ReportSource : 0, true);
        CTHitboxQuery::DebugResult(*GetWorld(), Hit, Result);
        if (!IsValid(this))
        {
            return;
        }
        if (Result != FCTHitRecords::EResult::Filtered)
        {
            ConsumeContact();
            if (!IsValid(this) || bLocallySpent)
            {
                return;
            }
        }
    }
}

void ACTProjectile::OnStopped(const FHitResult& Hit)
{
    if (!CTHitboxQuery::IsServer(this) && !bLocalProjectile)
    {
        return;
    }
    if (ImpactCue.IsValid() || bUseImpactArea)
    {
        PlayImpactCue(Hit.ImpactPoint, Hit.ImpactNormal);
    }
    Destroy();
}

void ACTProjectile::PlayImpactCue_Implementation(FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal)
{
    if (bUseImpactArea)
    {
        SweepImpactArea(Location, Normal);
    }
    FGameplayCueParameters Params;
    Params.Location = Location;
    Params.Normal = Normal;
    Params.Instigator = Attacker.IsValid() ? Attacker.Get() : GetOwner();
    Params.EffectCauser = this;
    if (auto* Manager = UAbilitySystemGlobals::Get().GetGameplayCueManager(); ImpactCue.IsValid() && Manager)
    {
        Manager->HandleGameplayCue(this, ImpactCue, EGameplayCueEvent::Executed, Params);
    }
}

void ACTProjectile::SweepImpactArea(FVector Location, FVector Normal)
{
    FTransform Center;
    AActor* Source = Attacker.IsValid() ? Attacker.Get() : GetInstigator();
    if (!UCTHitLibrary::ShouldDetect(Source, this) ||
        !CTHitboxQuery::MakeAreaTransform(*this, ImpactArea, Location + Normal * 0.1f, Center))
    {
        return;
    }
    if (ImpactArea.Origin == ECTAreaOrigin::Actor)
    {
        Center.SetLocation(Location + GetActorTransform().TransformVectorNoScale(ImpactArea.Offset));
    }
    const bool bServer = CTHitboxQuery::IsServer(this);
    auto* Reports = GetWorld()->GetSubsystem<UCTHitReports>();
    FCTHitRecords AreaRecords;
    FCTHitReport Report;
    Report.SourceType = ECTHitSourceType::Projectile;
    Report.SourceActor = bLocalProjectile ? nullptr : this;
    Report.SourceSerial = ReportSource;
    Report.HitIndex = HitIndex;
    Report.Sequence = FireSequence;
    Report.bImpactArea = true;
    const auto HitData = Presentation.MakeHitData();
    CTHitboxQuery::FindAreaHits(*GetWorld(), Source, this, Center, TraceChannel, ImpactArea, [&](const FHitResult& Hit, float Falloff)
    {
        FCTHitContext Context{Source, Hit.GetActor(), Hit, &Payload, 1, Falloff};
        Context.SourceLocation = Center.GetLocation();
        Context.Detector = this;
        Context.AttackerTeam = Team;
        const auto Result = Reports->Confirm(Context, ImpactArea.Policy, AreaRecords, HitData, Report, bServer ? ReportSource : 0, false);
        CTHitboxQuery::DebugResult(*GetWorld(), Hit, Result);
    });
}
