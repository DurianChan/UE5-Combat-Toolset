#include "Hitbox/CTHitLibrary.h"
#include "Combo/CTComboTypes.h"
#include "Defense/CTDefenseLibrary.h"
#include "Defense/CTGA_Defense.h"
#include "Hitbox/CTHitboxSettings.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/CTCombatAttributes.h"
#include "AbilitySystemGlobals.h"
#include "GameplayCueManager.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/PlayerController.h"
#include "CTGameplayTags.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"

namespace
{
TAutoConsoleVariable<int32> CVarCTHostOnly(TEXT("ct.Hitbox.HostOnly"), 0,
    TEXT("Use the host as the judge for all hitbox queries."));
}

bool UCTHitLibrary::IsHostOnly()
{
    return CVarCTHostOnly.GetValueOnGameThread() != 0;
}

const APawn* UCTHitLibrary::FindJudgePawn(const AActor* Attacker, const AActor* Target)
{
    if (!IsHostOnly())
    {
        if (const APawn* Pawn = Cast<APawn>(Target); Pawn && Pawn->IsPlayerControlled())
        {
            return Pawn;
        }
        const APawn* Pawn = Cast<APawn>(Attacker);
        if (!Pawn && Attacker)
        {
            Pawn = Attacker->GetInstigator();
        }
        if (Pawn && Pawn->IsPlayerControlled())
        {
            return Pawn;
        }
    }
    return nullptr;
}

bool UCTHitLibrary::IsJudgedLocally(const AActor* Attacker, const AActor* Target)
{
    if (const APawn* Judge = FindJudgePawn(Attacker, Target))
    {
        return Judge->IsLocallyControlled();
    }
    const AActor* Subject = Target ? Target : Attacker;
    return Subject && Subject->GetNetMode() != NM_Client;
}

bool UCTHitLibrary::ShouldDetect(const AActor* Attacker, const AActor* Detector)
{
    const AActor* Subject = Detector ? Detector : Attacker;
    if (!IsValid(Subject) || !Subject->GetWorld() || !Subject->GetWorld()->IsGameWorld())
    {
        return false;
    }
    if (Subject->GetNetMode() != NM_Client)
    {
        return true;
    }
    if (IsHostOnly())
    {
        return false;
    }
    for (auto It = Subject->GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        const APlayerController* PC = It->Get();
        const APawn* Pawn = PC && PC->IsLocalController() ? PC->GetPawn() : nullptr;
        if (Pawn && (Pawn == Attacker || GetTeamAttitude(Attacker, Pawn) == ETeamAttitude::Hostile))
        {
            return true;
        }
    }
    return false;
}

void UCTHitLibrary::PlayHitCue(AActor* Target, FGameplayTag Tag, const FGameplayCueParameters& Cue)
{
    if (IsValid(Target) && Tag.IsValid())
    {
        UAbilitySystemGlobals::Get().GetGameplayCueManager()->HandleGameplayCue(Target, Tag, EGameplayCueEvent::Executed, Cue);
    }
}

UAbilitySystemComponent* UCTHitLibrary::FindAbilitySystem(const AActor* Actor)
{
    if (!IsValid(Actor))
    {
        return nullptr;
    }
    if (auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor, true))
    {
        return ASC;
    }
    const auto* Pawn = Cast<APawn>(Actor);
    return Pawn ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn->GetPlayerState(), true) : nullptr;
}

FGenericTeamId UCTHitLibrary::GetTeam(const AActor* Actor)
{
    if (const auto* Team = Cast<IGenericTeamAgentInterface>(Actor))
    {
        return Team->GetGenericTeamId();
    }
    if (const auto* Pawn = Cast<APawn>(Actor))
    {
        if (const auto* Team = Cast<IGenericTeamAgentInterface>(Pawn->GetController()))
        {
            return Team->GetGenericTeamId();
        }
    }
    if (const auto* ASC = Cast<UCTAbilitySystemComponent>(FindAbilitySystem(Actor)))
    {
        return ASC->TeamId;
    }
    return FGenericTeamId::NoTeam;
}

ETeamAttitude::Type UCTHitLibrary::GetTeamAttitude(const AActor* A, const AActor* B)
{
    const APawn* AttackerPawn = Cast<APawn>(A);
    const APawn* TargetPawn = Cast<APawn>(B);
    if (AttackerPawn && TargetPawn && AttackerPawn->IsPlayerControlled() && TargetPawn->IsPlayerControlled())
    {
        return ETeamAttitude::Friendly;
    }
    const FGenericTeamId Team = GetTeam(A);
    return Team != FGenericTeamId::NoTeam && Team == GetTeam(B) ? ETeamAttitude::Friendly : ETeamAttitude::Hostile;
}

bool UCTHitLibrary::IsOwnedBy(const AActor* Actor, const AActor* Owner)
{
    return Actor && Owner && (Actor == Owner || Actor->IsOwnedBy(Owner));
}

UAbilitySystemComponent* UCTHitLibrary::FindEligibleTarget(const FCTHitContext& Context)
{
    const AActor* Target = Context.Target.Get();
    const AActor* Attacker = Context.Attacker.Get();
    if (!IsValid(Target) ||
        Target == Context.Detector.Get() || IsOwnedBy(Target, Attacker))
    {
        return nullptr;
    }
    const FGenericTeamId Team = Context.AttackerTeam.Get(FGenericTeamId::NoTeam);
    if (Attacker ? GetTeamAttitude(Attacker, Target) == ETeamAttitude::Friendly :
        Team != FGenericTeamId::NoTeam && Team == GetTeam(Target))
    {
        return nullptr;
    }
    UAbilitySystemComponent* ASC = FindAbilitySystem(Target);
    if (const auto* Combat = Cast<UCTAbilitySystemComponent>(ASC); Combat && Combat->IsExecuting()) return nullptr;
    if (ASC && (ASC->HasMatchingGameplayTag(CTGameplayTags::Dead) || ASC->HasMatchingGameplayTag(CTGameplayTags::Counter) ||
        (Context.bCheckInvulnerability && ASC->HasMatchingGameplayTag(CTGameplayTags::Invulnerable))))
    {
        return nullptr;
    }
    if (ASC && Context.TargetRequirements && !Context.TargetRequirements->IsEmpty())
    {
        FGameplayTagContainer Tags;
        ASC->GetOwnedGameplayTags(Tags);
        if (!Context.TargetRequirements->RequirementsMet(Tags))
        {
            return nullptr;
        }
    }
    return ASC;
}

FCTHitPayload UCTHitLibrary::MakeHitPayload(AActor* Attacker, FGameplayEffectSpecHandle DamageSpec,
    FGameplayTag HitCue, FGameplayTagContainer AttackTags, int32 HitIndex)
{
    FCTHitPayload Out;
    if (IsValid(Attacker) && Attacker->HasAuthority() && Attacker->GetNetMode() != NM_Client)
    {
        Out.DamageSpec = MoveTemp(DamageSpec);
        Out.HitCue = HitCue;
        Out.AttackTags = MoveTemp(AttackTags);
        Out.SourceObject = Attacker;
        Out.HitIndex = HitIndex;
    }
    return Out;
}

bool UCTHitLibrary::ResolveHit(const FCTHitContext& Context)
{
    if (!Context.Target.IsValid() || Context.Target->GetNetMode() == NM_Client || !Context.Target->HasAuthority())
    {
        return false;
    }
    const FCTHitPayload* Payload = Context.Payload;
    UAbilitySystemComponent* TargetASC = Payload && Payload->DamageSpec.IsValid()
        ? FindEligibleTarget(Context) : nullptr;
    if (!TargetASC)
    {
        return false;
    }

    FGameplayEffectSpec Spec(*Payload->DamageSpec.Data);
    if (!Spec.GetContext().IsValid())
    {
        return false;
    }
    Spec.DuplicateEffectContext(); // Unlike SetContext, this does not capture source attributes again.
    FGameplayEffectContextHandle EffectContext = Spec.GetContext();
    const bool bHadOrigin = EffectContext.HasOrigin();
    const FVector Origin = EffectContext.GetOrigin();
    EffectContext.AddHitResult(Context.Hit, true);
    if (Context.SourceLocation.IsSet())
    {
        EffectContext.AddOrigin(Context.SourceLocation.GetValue());
    }
    else if (bHadOrigin)
    {
        EffectContext.AddOrigin(Origin);
    }
    else if (Context.Attacker.IsValid())
    {
        EffectContext.AddOrigin(Context.Attacker->GetActorLocation());
    }
    Spec.SetSetByCallerMagnitude(CTGameplayTags::HitIndex, Context.Payload->HitIndex);
    Spec.SetSetByCallerMagnitude(CTGameplayTags::HitCount, Context.HitCount);
    Spec.SetSetByCallerMagnitude(CTGameplayTags::DamageFalloff, Context.Falloff);
    Spec.AppendDynamicAssetTags(Payload->AttackTags);

    FGameplayEventData Data;
    Data.Instigator = Context.Attacker.Get();
    Data.Target = Context.Target.Get();
    Data.ContextHandle = EffectContext;
    Data.InstigatorTags = Payload->AttackTags;
    FCTHitReport LocalDefense;
    const FCTHitReport* Defense = Context.DefenseReport;
    if (!Defense)
    {
        LocalDefense.SourceType = Context.SourceType;
        LocalDefense.Attacker = Context.Attacker.Get();
        CTDefenseLibrary::ResolveDefense(Context.Target.Get(), Payload->HitData, EffectContext.GetOrigin(), LocalDefense);
        Defense = &LocalDefense;
    }
    if (CTCombo::IsTimingDebugEnabled())
        UE_LOG(LogTemp, Display, TEXT("CTTiming %s -> %s contact %s parryable=%d reported=%d"),
            *GetNameSafe(Context.Attacker.Get()), *GetNameSafe(Context.Target.Get()),
            *UEnum::GetValueAsString(Defense->Defense), Payload->HitData.AttackTags.HasTag(CTGameplayTags::AttackParryable),
            Context.DefenseReport != nullptr);
    FGameplayTag HitCue = Payload->HitCue;
    UAbilitySystemComponent* SourceASC = FindAbilitySystem(Context.Attacker.Get());
    const bool bWasStaggered = TargetASC->HasMatchingGameplayTag(CTGameplayTags::Staggered);
    const float PostureCost = FMath::Max(0.f, Payload->HitData.PostureDamage);
    // Settle only confirmed contacts. Remote defenders already sampled their notify at contact time.
    if (Defense->Defense == ECTDefenseResult::Parried)
    {
        if (auto* Parry = Cast<UCTGA_Parry>(TargetASC->GetAnimatingAbility()))
        {
            Parry->ConfirmParry();
        }
    }
    if (Defense->Defense != ECTDefenseResult::None)
    {
        CTDefenseLibrary::PresentDefense(*TargetASC, Context.Attacker.Get(), Payload->HitData, *Defense);
    }
    switch (Defense->Defense)
    {
    case ECTDefenseResult::Blocked:
        CTDefenseLibrary::ApplyDefenseEffect(Context.Attacker.Get(), *TargetASC, TEXT("GE_PostureDamage"), PostureCost);
        HitCue = CTGameplayTags::CueBlock;
        break;
    case ECTDefenseResult::PerfectBlocked:
        // A successful deflection must leave enough posture to break on the next ordinary contact.
        CTDefenseLibrary::ApplyDefenseEffect(Context.Attacker.Get(), *TargetASC, TEXT("GE_PostureDamage"),
            FMath::Min(PostureCost * .25f, FMath::Max(0.f, TargetASC->GetNumericAttribute(UCTCombatAttributes::GetPostureAttribute()) - 1.f)));
        if (SourceASC)
        {
            const float Cost = PostureCost * GetDefault<UCTHitboxSettings>()->PerfectBlockPostureMultiplier;
            CTDefenseLibrary::ApplyDefenseEffect(Context.Target.Get(), *SourceASC, TEXT("GE_PostureDamage"), Cost);
        }
        HitCue = CTGameplayTags::CuePerfectBlock;
        break;
    case ECTDefenseResult::GuardBroken:
        CTDefenseLibrary::ApplyDefenseEffect(Context.Attacker.Get(), *TargetASC, TEXT("GE_PostureDamage"),
            TargetASC->GetNumericAttribute(UCTCombatAttributes::GetPostureAttribute()));
        break;
    case ECTDefenseResult::Parried:
        if (SourceASC)
        {
            auto Counter = CTDefenseLibrary::MakeCounterEvent(Context.Target.Get(), Context.Attacker.Get(), *Defense);
            Counter.EventTag = CTGameplayTags::Parried;
            SourceASC->HandleGameplayEvent(Counter.EventTag, &Counter);
        }
        HitCue = CTGameplayTags::CueParry;
        break;
    default:
        break;
    }
    const auto Health = UCTCombatAttributes::GetHealthAttribute();
    const bool bHasHealth = TargetASC->HasAttributeSetForAttribute(Health);
    const float Before = bHasHealth ? TargetASC->GetNumericAttribute(Health) : 0.f;
    const bool bTakesDamage = Defense->Defense == ECTDefenseResult::None || Defense->Defense == ECTDefenseResult::GuardBroken;
    if (bTakesDamage && !TargetASC->ApplyGameplayEffectSpecToSelf(Spec).WasSuccessfullyApplied())
    {
        return false;
    }
    const float Damage = bHasHealth ? FMath::Max(0.f, Before - TargetASC->GetNumericAttribute(Health)) : 0.f;

    if (Defense->Defense == ECTDefenseResult::None && Damage > 0.f && TargetASC->GetNumericAttribute(Health) > 0.f && PostureCost > 0.f)
    {
        CTDefenseLibrary::ApplyDefenseEffect(Context.Attacker.Get(), *TargetASC, TEXT("GE_PostureDamage"), PostureCost * .75f);
    }
    // Only the server knows whether the hit actually removed health.
    const bool bShowDamage = bTakesDamage && Damage > 0.f;
    if (IsValid(TargetASC) && (HitCue.IsValid() || bShowDamage))
    {
        FGameplayCueParameters Cue(Spec);
        Cue.AggregatedSourceTags.AppendTags(Data.InstigatorTags);
        Cue.Location = Context.Hit.ImpactPoint;
        Cue.Normal = Context.Hit.ImpactNormal;
        Cue.Instigator = Context.Attacker;
        auto* CueASC = Cast<UCTAbilitySystemComponent>(FindAbilitySystem(Context.Attacker.Get()));
        if (!CueASC)
        {
            CueASC = Cast<UCTAbilitySystemComponent>(TargetASC);
        }
        auto Dispatch = [&](FGameplayTag Tag, APawn* PredictedBy)
        {
            if (CueASC)
            {
                CueASC->MulticastHitCue(Context.Target.Get(), Tag, Cue, PredictedBy);
            }
            else
            {
                PlayHitCue(Context.Target.Get(), Tag, Cue);
            }
        };
        if (HitCue.IsValid() && HitCue != CTGameplayTags::CueDamage)
        {
            const bool bServerResolvedParry = Defense->Defense == ECTDefenseResult::Parried && !Context.DefenseReport;
            Dispatch(HitCue, bServerResolvedParry ? nullptr : Context.Reporter.Get());
        }
        if (bShowDamage)
        {
            // Bias the spray along the sweep while keeping it outside the hit surface.
            // Remote reports and overlaps may only provide a contact normal.
            const FVector Sweep = (Context.Hit.TraceEnd - Context.Hit.TraceStart).GetSafeNormal();
            const FVector Tangent = FVector::VectorPlaneProject(Sweep, Context.Hit.ImpactNormal);
            Cue.Normal = (Context.Hit.ImpactNormal + 1.5 * Tangent).GetSafeNormal();
            Dispatch(CTGameplayTags::CueDamage, nullptr);
        }
    }
    if (IsValid(SourceASC))
    {
        if (auto* CombatASC = Cast<UCTAbilitySystemComponent>(SourceASC);
            CombatASC && Context.bApplyAttackerHitStop &&
            (Context.Reporter.IsExplicitlyNull() || Context.AttackerMontageInstance != INDEX_NONE))
        {
            CombatASC->ApplyHitStop(Payload->HitData.AttackerHitStop, Context.AttackerMontageInstance);
        }
        Data.EventTag = CTGameplayTags::CombatHit;
        Data.EventMagnitude = Context.HitCount;
        Data.TargetTags.AddTag(CTGameplayTags::DefenseResult);
        auto* ResultData = new FCTDefenseHitData();
        ResultData->Result = Defense->Defense;
        Data.TargetData.Add(ResultData);
        SourceASC->HandleGameplayEvent(Data.EventTag, &Data);
    }
    if (IsValid(TargetASC) && bTakesDamage)
    {
        Data.EventTag = CTGameplayTags::CombatDamaged;
        Data.EventMagnitude = Damage;
        TargetASC->HandleGameplayEvent(Data.EventTag, &Data);
        // The breaking blow plays stagger entry. Later hits can interrupt that pose without extending the window.
        if (Defense->Defense == ECTDefenseResult::None && Context.Reporter.Get() != Context.Target.Get() &&
            (bWasStaggered || !TargetASC->HasMatchingGameplayTag(CTGameplayTags::Staggered)))
        {
            if (auto* ASC = Cast<UCTAbilitySystemComponent>(TargetASC))
            {
                ASC->NotifyConfirmedHit(Context.Attacker.Get(),
                    Payload->HitData.Reaction, EffectContext.GetOrigin(), true, Context.bDirectMelee);
            }
        }
    }
    return true;
}
