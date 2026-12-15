#include "Hitbox/CTAreaEffect.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "Hitbox/CTHitReports.h"
#include "Hitbox/CTHitboxSettings.h"
#include "Hitbox/CTHitboxQuery.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

ACTAreaEffect::ACTAreaEffect()
{
    bReplicates = true;
    SetReplicateMovement(true);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("AreaRoot")));
}

ACTAreaEffect* ACTAreaEffect::SpawnAreaEffect(AActor* Attacker, TSubclassOf<ACTAreaEffect> Class,
    const FCTAreaQuery& Area, const FCTHitPayload& Payload, FVector TargetLocation)
{
    FTransform Center;
    if (!Class || !Payload.DamageSpec.IsValid() || !CTHitboxQuery::IsServer(Attacker) ||
        !CTHitboxQuery::MakeAreaTransform(*Attacker, Area, TargetLocation, Center))
    {
        return nullptr;
    }
    auto* Actor = Attacker->GetWorld()->SpawnActorDeferred<ACTAreaEffect>(Class, Center, Attacker, Cast<APawn>(Attacker),
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (Actor)
    {
        Actor->Area = Area;
        Actor->Payload = Payload;
        Actor->Payload.SourceObject = Actor;
        Actor->Attacker = Attacker;
        Actor->Team = UCTHitLibrary::GetTeam(Attacker);
        Actor->TeamSnapshot = Actor->Team;
        Actor->Presentation.SetFrom(Payload);
        Actor->HitIndex = Payload.HitIndex;
        Actor->FinishSpawning(Center);
    }
    return Actor;
}

void ACTAreaEffect::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, WarmupTime, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, Duration, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, Area, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, TickInterval, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, Presentation, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, TeamSnapshot, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, ReportSource, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, HitIndex, COND_InitialOnly);
    DOREPLIFETIME_CONDITION(ACTAreaEffect, ServerStartTime, COND_InitialOnly);
}

void ACTAreaEffect::BeginPlay()
{
    Super::BeginPlay();
    if (CTHitboxQuery::IsServer(this))
    {
        if (!Payload.DamageSpec.IsValid())
        {
            Destroy();
            return;
        }
        FCTReportSource Source;
        Source.Attacker = Attacker;
        Source.Actor = this;
        Source.Payload = Payload;
        Source.Type = ECTHitSourceType::AreaEffect;
        Source.Policy = Area.Policy;
        Source.Location = GetActorLocation();
        Source.Team = Team;
        ReportSource = GetWorld()->GetSubsystem<UCTHitReports>()->Register(MoveTemp(Source));
        ServerStartTime = GetWorld()->GetTimeSeconds();
    }
    else
    {
        Attacker = GetOwner();
        Team = TeamSnapshot;
    }
    Records = MakeShared<FCTHitRecords>();
    Timer = GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::Advance);
}

void ACTAreaEffect::Advance()
{
    const double ActiveStart = ServerStartTime + FMath::Max(0.f, WarmupTime);
    const double Interval = FMath::Max(0.01f, TickInterval);
    const double End = ActiveStart + FMath::Max(0.f, Duration);
    const bool bServer = CTHitboxQuery::IsServer(this);
    const auto* State = GetWorld()->GetGameState();
    if (!bServer && (!State || ReportSource == 0))
    {
        Timer = GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::Advance);
        return;
    }
    const double Now = bServer ? GetWorld()->GetTimeSeconds() : State->GetServerWorldTimeSeconds();
    const int32 CurrentPulse = FMath::Max(0, FMath::FloorToInt((Now - ActiveStart + UE_KINDA_SMALL_NUMBER) / Interval));
    if (PulseIndex == INDEX_NONE)
    {
        PulseIndex = CurrentPulse;
    }
    const double Due = ActiveStart + PulseIndex * Interval;
    // Do not replay multiple ticks against a single physics pose after a server hitch.
    if (Due <= Now + UE_KINDA_SMALL_NUMBER && Due <= End + UE_KINDA_SMALL_NUMBER)
    {
        const int32 Pulse = FMath::Min(CurrentPulse, FMath::FloorToInt((End - ActiveStart + UE_KINDA_SMALL_NUMBER) / Interval));
        auto* Reports = GetWorld()->GetSubsystem<UCTHitReports>();
        AActor* Source = Attacker.IsValid() ? Attacker.Get() : GetInstigator();
        if (UCTHitLibrary::ShouldDetect(Source, this))
        {
            FCTHitReport Report;
            Report.SourceType = ECTHitSourceType::AreaEffect;
            Report.SourceActor = this;
            Report.HitIndex = HitIndex;
            Report.SourceSerial = ReportSource;
            Report.Sequence = Pulse;
            const FTransform Center = GetActorTransform();
            const auto HitData = Presentation.MakeHitData();
            CTHitboxQuery::FindAreaHits(*GetWorld(), Source, this, Center, TraceChannel, Area, [&](const FHitResult& Hit, float Falloff)
            {
                FCTHitContext Context{Source, Hit.GetActor(), Hit, &Payload, 1, Falloff};
                Context.SourceLocation = Center.GetLocation();
                Context.Detector = this;
                Context.AttackerTeam = Team;
                const auto Result = Reports->Confirm(Context, Area.Policy, *Records, HitData, Report, ReportSource, false);
                CTHitboxQuery::DebugResult(*GetWorld(), Hit, Result);
            });
        }
        PulseIndex = Pulse + 1;
    }
    if (!IsValid(this))
    {
        return;
    }
    if (Now + UE_KINDA_SMALL_NUMBER >= End)
    {
        if (bServer)
        {
            bSourceClosed = true;
            GetWorld()->GetSubsystem<UCTHitReports>()->Close(ReportSource, GetActorLocation());
            const float Grace = GetDefault<UCTHitboxSettings>()->ReportGrace;
            if (GetNetMode() != NM_Standalone && !UCTHitLibrary::IsHostOnly() && Grace > 0.f)
            {
                SetLifeSpan(Grace);
            }
            else
            {
                Destroy();
            }
        }
    }
    else
    {
        const double Next = FMath::Min(End, ActiveStart + PulseIndex * Interval);
        GetWorldTimerManager().SetTimer(Timer, this, &ThisClass::Advance, FMath::Max(0.001, Next - Now), false);
    }
}

void ACTAreaEffect::EndPlay(const EEndPlayReason::Type Reason)
{
    GetWorldTimerManager().ClearTimer(Timer);
    if (!bSourceClosed && CTHitboxQuery::IsServer(this))
    {
        GetWorld()->GetSubsystem<UCTHitReports>()->Close(ReportSource, GetActorLocation());
    }
    Super::EndPlay(Reason);
}
