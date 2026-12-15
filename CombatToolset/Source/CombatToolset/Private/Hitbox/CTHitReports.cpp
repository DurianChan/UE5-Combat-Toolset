#include "Hitbox/CTHitReports.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "CTGameplayTags.h"
#include "Defense/CTDefenseLibrary.h"
#include "GameFramework/Pawn.h"
#include "Hitbox/CTHitboxComponent.h"
#include "Hitbox/CTHitboxSettings.h"
#include "Hitbox/CTProjectile.h"

namespace
{
double ReportGrace()
{
    return FMath::Max(0.f, GetDefault<UCTHitboxSettings>()->ReportGrace);
}
}

uint64 UCTHitReports::Register(FCTReportSource Source)
{
    if (GetWorld()->GetNetMode() == NM_Client || !Source.Payload.DamageSpec.IsValid())
    {
        return 0;
    }
    const uint64 Id = ++NextSource;
    Sources.Add(Id, MoveTemp(Source));
    return Id;
}

void UCTHitReports::Close(uint64 Id, TOptional<FVector> FinalLocation)
{
    if (auto* Source = Sources.Find(Id))
    {
        Source->Location = FinalLocation.Get(Source->Location);
        Source->ExpiresAt = GetWorld()->GetTimeSeconds() + ReportGrace();
    }
}

int32 UCTHitReports::NextProjectileSequence(AActor* Attacker, int32 HitIndex)
{
    for (auto It = ProjectileSequences.CreateIterator(); It; ++It)
    {
        if (!It.Key().IsValid())
        {
            It.RemoveCurrent();
        }
    }
    return ++ProjectileSequences.FindOrAdd(Attacker).FindOrAdd(HitIndex);
}

void UCTHitReports::Receive(APawn* Reporter, const FCTHitReport& Report)
{
    FCTPendingHitReport Entry;
    Entry.Reporter = Reporter;
    Entry.Hit = Report;
    Entry.ExpiresAt = GetWorld()->GetTimeSeconds() + ReportGrace();
    if (!Process(Entry))
    {
        Pending.Add(MoveTemp(Entry));
    }
}

bool UCTHitReports::HasPendingVictimHit(const AActor* Victim) const
{
    return Pending.ContainsByPredicate([Victim](const FCTPendingHitReport& Entry)
    {
        return Entry.Hit.Target == Victim && Entry.Reporter.Get() == Victim;
    });
}

bool UCTHitReports::Process(const FCTPendingHitReport& Entry)
{
    const FCTHitReport& Report = Entry.Hit;
    AActor* Attacker = Report.Attacker;
    AActor* Target = Report.Target;
    APawn* Reporter = Entry.Reporter.Get();
    const auto Reject = [&](const TCHAR* Reason)
    {
        CTHitboxQuery::DebugRejected(*GetWorld(), Report, Reason);
        return true;
    };
    if (!IsValid(Target) || !Reporter || Reporter->IsLocallyControlled() ||
        Reporter != UCTHitLibrary::FindJudgePawn(Attacker, Target))
    {
        return Reject(TEXT("invalid target or judge"));
    }
    FCTHitContext Context;
    Context.Attacker = Attacker;
    Context.Target = Target;
    Context.Detector = Report.SourceActor;
    Context.Reporter = Reporter;
    Context.SourceLocation = Report.SourceLocation;
    Context.Falloff = Report.Falloff;
    Context.SourceType = Report.SourceType;
    Context.DefenseReport = Reporter == Target ? &Report : nullptr;
    if (!FMath::IsFinite(Context.Falloff) || Report.Contact <= 0 || !UCTHitLibrary::FindEligibleTarget(Context))
    {
        return Reject(TEXT("ineligible target or contact"));
    }

    const double Now = GetWorld()->GetTimeSeconds();
    FCTReportSource* Match = nullptr;
    uint64 MatchId = 0;
    const bool bPlayerProjectile = Report.SourceType == ECTHitSourceType::Projectile && Report.SourceSerial == 0 &&
        Cast<APawn>(Attacker) && CastChecked<APawn>(Attacker)->IsPlayerControlled();
    bool bExactProjectile = false;
    for (auto& Pair : Sources)
    {
        auto& Source = Pair.Value;
        if (Source.ExpiresAt < Now || Source.Type != Report.SourceType ||
            Source.Attacker.Get() != Attacker || Source.Payload.HitIndex != Report.HitIndex)
        {
            continue;
        }
        if (bPlayerProjectile)
        {
            if (!Source.bPlayerProjectile)
            {
                continue;
            }
            if (Source.ClientSequence == Report.Sequence ||
                (Source.ClientSequence == INDEX_NONE && Source.Sequence == Report.Sequence))
            {
                Match = &Source;
                MatchId = Pair.Key;
                bExactProjectile = true;
                break;
            }
            if (Source.ClientSequence == INDEX_NONE && Source.Sequence <= Report.Sequence &&
                Source.Impacts < Source.PierceLimit && (!Match || Pair.Key < MatchId))
            {
                Match = &Source;
                MatchId = Pair.Key;
            }
        }
        else if (Report.SourceSerial > 0 ? Pair.Key == static_cast<uint64>(Report.SourceSerial) :
            (Source.Actor.Get() == Report.SourceActor && Source.Animation.Get() == Report.Animation && Pair.Key > MatchId))
        {
            Match = &Source;
            MatchId = Pair.Key;
        }
    }
    if (!Match || (bPlayerProjectile && !bExactProjectile && Now < Entry.ExpiresAt))
    {
        return Now >= Entry.ExpiresAt ? Reject(TEXT("no matching source within report grace period")) : false;
    }
    if (bPlayerProjectile)
    {
        Match->ClientSequence = Report.Sequence;
    }
    Context.AttackerTeam = Match->Team;
    Context.Detector = Match->Actor;
    Context.bDirectMelee = Match->Type == ECTHitSourceType::MeleeWindow;
    const AActor* Origin = (Match->Type == ECTHitSourceType::AreaEffect || Match->Type == ECTHitSourceType::Projectile)
        ? Match->Actor.Get() : Attacker;
    const FVector HostLocation = IsValid(Origin) ? Origin->GetActorLocation() : Match->Location;
    const float MaxDistance = FMath::Max(0.f, GetDefault<UCTHitboxSettings>()->MaxReportDistance);
    if (FVector::DistSquared(HostLocation, Target->GetActorLocation()) > FMath::Square(MaxDistance))
    {
        return Reject(TEXT("target beyond report distance"));
    }
    if ((Report.bImpactArea && !Match->bHasImpactArea) ||
        (!Report.bImpactArea && Match->bTracksPiercing && Match->Impacts >= Match->PierceLimit))
    {
        return Reject(TEXT("projectile contact already spent"));
    }
    const int32 Contact = Report.SourceType == ECTHitSourceType::AreaEffect ? 0 : Report.Contact;
    const int64 ContactKey = (static_cast<int64>(Report.Sequence) * (1ll << 32)) +
        (Report.bImpactArea ? -static_cast<int64>(Contact) : Contact);
    if (const auto* Contacts = Match->AcceptedContacts.Find(Target); Contacts && Contacts->Contains(ContactKey))
    {
        return Reject(TEXT("duplicate contact"));
    }
    Context.Hit = FHitResult(Target, CTHitboxQuery::FindMesh(Target), Report.ImpactPoint, Report.ImpactNormal);
    Context.Hit.BoneName = Report.BoneName;
    Context.AttackerMontageInstance = Match->Playback;
    auto& Records = Report.bImpactArea ? Match->ImpactRecords : Match->Records;
    const auto& Policy = Report.bImpactArea ? Match->ImpactPolicy : Match->Policy;
    if (!Records.Record(Context, Policy, Now))
    {
        return Reject(TEXT("source hit policy"));
    }
    Match->AcceptedContacts.FindOrAdd(Target).Add(ContactKey);
    Context.bDirectMelee = Report.SourceType == ECTHitSourceType::MeleeWindow;
    Context.bApplyAttackerHitStop = !Records.bUsedHitStop;
    Records.bUsedHitStop = true;
    // GE execution and hit events can register or close sources.
    const FCTHitPayload Payload = Match->Payload;
    Context.Payload = &Payload;
    auto Projectile = Cast<ACTProjectile>(Match->Actor.Get());
    if (!Report.bImpactArea && Match->bTracksPiercing)
    {
        ++Match->Impacts;
    }
    const bool bApplied = UCTHitLibrary::ResolveHit(Context);
    if (IsValid(Projectile) && !Report.bImpactArea)
    {
        Projectile->ConsumeContact();
    }
    if (!bApplied)
    {
        return Reject(TEXT("damage effect rejected"));
    }
    CTHitboxQuery::DebugResult(*GetWorld(), Context.Hit, FCTHitRecords::EResult::Applied);
    if (auto* Hitbox = IsValid(Attacker) ? Attacker->FindComponentByClass<UCTHitboxComponent>() : nullptr)
    {
        Hitbox->OnHit.Broadcast(Target, Context.Hit);
    }
    return true;
}

FCTHitRecords::EResult UCTHitReports::Confirm(FCTHitContext Context, const FCTHitPolicy& Policy, FCTHitRecords& LocalRecords,
    const FCTHitData& HitData, FCTHitReport Report, uint64 SourceId, bool bOncePerFrame)
{
    using EResult = FCTHitRecords::EResult;
    AActor* Attacker = Context.Attacker.Get();
    AActor* Target = Context.Target.Get();
    if (!UCTHitLibrary::IsJudgedLocally(Attacker, Target))
    {
        return EResult::Filtered;
    }
    FCTReportSource* Source = Sources.Find(SourceId);
    FCTHitRecords& Records = Source ? (Report.bImpactArea ? Source->ImpactRecords : Source->Records) : LocalRecords;
    if (Source && Source->bTracksPiercing && !Report.bImpactArea && Source->Impacts >= Source->PierceLimit)
    {
        return EResult::Filtered;
    }
    const bool bServer = GetWorld()->GetNetMode() != NM_Client;
    Context.bCheckInvulnerability = !bServer || !UCTHitLibrary::IsHostOnly();
    const APawn* Judge = UCTHitLibrary::FindJudgePawn(Attacker, Target);
    auto* Reporter = bServer ? nullptr : Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Judge));
    if ((!bServer && !Reporter) || !Records.Record(Context, Policy, GetWorld()->GetTimeSeconds(), bOncePerFrame))
    {
        return EResult::Filtered;
    }
    Context.bDirectMelee = Report.SourceType == ECTHitSourceType::MeleeWindow;
    Context.SourceType = Report.SourceType;
    Context.bApplyAttackerHitStop = !Records.bUsedHitStop;
    Records.bUsedHitStop = true;
    auto* Hitbox = IsValid(Attacker) ? Attacker->FindComponentByClass<UCTHitboxComponent>() : nullptr;
    if (bServer)
    {
        if (Source && Source->bTracksPiercing && !Report.bImpactArea)
        {
            ++Source->Impacts;
        }
        if (!UCTHitLibrary::ResolveHit(Context))
        {
            return EResult::Rejected;
        }
        if (IsValid(Hitbox))
        {
            Hitbox->OnHit.Broadcast(Target, Context.Hit);
            Hitbox->OnLocalHit.Broadcast(Target, Context.Hit);
        }
        return EResult::Applied;
    }
    Report.Attacker = Attacker;
    Report.Target = Target;
    Report.ImpactPoint = Context.Hit.ImpactPoint;
    Report.ImpactNormal = Context.Hit.ImpactNormal.GetSafeNormal();
    Report.BoneName = Context.Hit.BoneName;
    Report.SourceLocation = Context.SourceLocation.Get(FVector::ZeroVector);
    Report.Falloff = Context.Falloff;
    Report.Contact = Context.HitCount;
    if (Judge == Target)
    {
        CTDefenseLibrary::ResolveDefense(Target, HitData, Report.SourceLocation, Report);
    }
    Reporter->QueueHitReport(Report);
    if (Judge == Attacker && Context.bApplyAttackerHitStop)
    {
        Reporter->ApplyHitStop(HitData.AttackerHitStop, Context.AttackerMontageInstance);
    }
    FGameplayTag CueTag = HitData.HitCue;
    if (Report.Defense == ECTDefenseResult::Blocked)
    {
        CueTag = CTGameplayTags::CueBlock;
    }
    else if (Report.Defense == ECTDefenseResult::PerfectBlocked)
    {
        CueTag = CTGameplayTags::CuePerfectBlock;
    }
    else if (Report.Defense == ECTDefenseResult::Parried)
    {
        CueTag = CTGameplayTags::CueParry;
    }
    if (CueTag.IsValid() && CueTag != CTGameplayTags::CueDamage)
    {
        FGameplayCueParameters Cue;
        Cue.Instigator = Attacker;
        Cue.EffectContext = Reporter->MakeEffectContext();
        Cue.EffectContext.AddInstigator(Attacker, Attacker);
        Cue.EffectContext.AddHitResult(Context.Hit);
        Cue.EffectContext.AddOrigin(Report.SourceLocation);
        Cue.Location = Report.ImpactPoint;
        Cue.Normal = Report.ImpactNormal;
        Cue.AggregatedSourceTags = HitData.AttackTags;
        if (HitData.Reaction.Strength.IsValid())
        {
            Cue.AggregatedSourceTags.AddTag(HitData.Reaction.Strength);
        }
        UCTHitLibrary::PlayHitCue(Target, CueTag, Cue);
    }
    if (Judge == Target)
    {
        if (Report.Defense == ECTDefenseResult::None)
        {
            Reporter->NotifyConfirmedHit(Attacker, HitData.Reaction, Report.SourceLocation, false, Context.bDirectMelee);
        }
        else
        {
            CTDefenseLibrary::PresentDefense(*Reporter, Attacker, HitData, Report);
        }
    }
    if (IsValid(Hitbox))
    {
        Hitbox->OnLocalHit.Broadcast(Target, Context.Hit);
    }
    return EResult::Applied;
}

void UCTHitReports::Tick(float)
{
    auto Waiting = MoveTemp(Pending);
    Pending.Reset();
    for (auto& Entry : Waiting)
    {
        if (!Process(Entry))
        {
            Pending.Add(MoveTemp(Entry));
        }
    }
    const double Now = GetWorld()->GetTimeSeconds();
    for (auto It = Sources.CreateIterator(); It; ++It)
    {
        if (It.Value().ExpiresAt < Now)
        {
            It.RemoveCurrent();
        }
    }
}

bool UCTHitReports::IsTickable() const
{
    return Super::IsTickable() && (!Sources.IsEmpty() || !Pending.IsEmpty());
}
