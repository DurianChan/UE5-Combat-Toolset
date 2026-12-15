#include "Defense/CTDefenseLibrary.h"
#include "CTAssetPaths.h"
#include "AI/CTCombatAI.h"
#include "Defense/CTGA_Defense.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/CTCombatAttributes.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CTGameplayTags.h"
#include "GameFramework/Character.h"
#include "Hitbox/CTHitLibrary.h"
#include "Hitbox/CTHitboxSettings.h"

namespace CTDefenseLibrary
{
FGameplayCueParameters MakeHeavyHitCue(AActor* Source, AActor& Victim)
{
    const auto* Character = Cast<ACharacter>(&Victim);
    const auto* Mesh = Character ? Character->GetMesh() : nullptr;
    static const FName Chest(TEXT("spine_04"));
    const FVector Outward = IsValid(Source)
        ? (Victim.GetActorLocation() - Source->GetActorLocation()).GetSafeNormal2D()
        : -Victim.GetActorForwardVector();

    FGameplayCueParameters Cue;
    Cue.Instigator = Source;
    Cue.Location = Mesh && Mesh->DoesSocketExist(Chest)
        ? Mesh->GetSocketLocation(Chest)
        : Victim.GetActorLocation() + FVector::UpVector * 35.f;
    Cue.Normal = (Outward + FVector::UpVector * .35f).GetSafeNormal();
    return Cue;
}

ECTDefenseResult ResolveDefense(const FGameplayTagContainer& Tags, FVector Location, FVector Forward, float Posture,
    const FCTHitData& HitData, FVector SourceLocation, ECTHitSourceType SourceType, float GuardHalfAngle)
{
    using namespace CTGameplayTags;
    const bool bBlock = Tags.HasTag(Blocking);
    const bool bParry = Tags.HasTag(Parrying) && Tags.HasTag(ParryWindow);
    if ((!bBlock && !bParry) || HitData.AttackTags.HasTag(AttackUnblockable))
    {
        return ECTDefenseResult::None;
    }
    const FVector Direction = (SourceLocation - Location).GetSafeNormal2D();
    const double Threshold = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(GuardHalfAngle, 0.f, 180.f)));
    if (Direction.IsNearlyZero() || FVector::DotProduct(Forward.GetSafeNormal2D(), Direction) + UE_KINDA_SMALL_NUMBER < Threshold)
    {
        return ECTDefenseResult::None;
    }
    if (bParry)
    {
        const bool bMelee = SourceType == ECTHitSourceType::MeleeWindow || SourceType == ECTHitSourceType::AreaHit;
        if (bMelee && HitData.AttackTags.HasTag(AttackParryable))
        {
            return ECTDefenseResult::Parried;
        }
    }
    else if (bBlock && Tags.HasTag(PerfectBlockWindow))
    {
        return ECTDefenseResult::PerfectBlocked;
    }
    return Posture >= FMath::Max(0.f, HitData.PostureDamage) ? ECTDefenseResult::Blocked : ECTDefenseResult::GuardBroken;
}

static const UDataTable* LoadCounters()
{
    return LoadObject<UDataTable>(nullptr, *CTAssetPaths::Resolve(TEXT("DT_ParryCounters.DT_ParryCounters")));
}

const FCTParryCounterRow* FindCounter(FName RowName)
{
    const UDataTable* Table = LoadCounters();
    return Table ? Table->FindRow<FCTParryCounterRow>(RowName, TEXT("Counter"), false) : nullptr;
}

void ResolveDefense(const AActor* Defender, const FCTHitData& HitData, FVector SourceLocation, FCTHitReport& Report)
{
    const UAbilitySystemComponent* ASC = UCTHitLibrary::FindAbilitySystem(Defender);
    if (!ASC)
    {
        return;
    }
    FGameplayTagContainer Tags;
    ASC->GetOwnedGameplayTags(Tags);
    if (Tags.HasTag(CTGameplayTags::ParryWindow))
    {
        const auto* Parry = Cast<UCTGA_Parry>(ASC->GetAnimatingAbility());
        if (!Parry || !Parry->HasOpenWindow()) Tags.RemoveTag(CTGameplayTags::ParryWindow);
    }
    const float GuardAngle = GetDefault<UCTHitboxSettings>()->GuardHalfAngle;
    Report.Defense = ResolveDefense(Tags, Defender->GetActorLocation(), Defender->GetActorForwardVector(),
        ASC->GetNumericAttribute(UCTCombatAttributes::GetPostureAttribute()), HitData, SourceLocation, Report.SourceType, GuardAngle);
    if (Report.Defense == ECTDefenseResult::Parried)
    {
        if (const UDataTable* Table = LoadCounters())
        {
            Report.CounterRow = SelectCounterRow(*Table, HitData.AttackTags, FMath::FRand());
        }
        if (const auto* AI=Defender->FindComponentByClass<UCTCombatAIComponent>(); AI && !AI->CanCounter(Report.Attacker))
            Report.CounterRow=NAME_None;
        if (Report.CounterRow.IsNone())
        {
            Tags.RemoveTag(CTGameplayTags::ParryWindow);
            Tags.AddTag(CTGameplayTags::Blocking);
            Report.Defense = ResolveDefense(Tags, Defender->GetActorLocation(), Defender->GetActorForwardVector(),
                ASC->GetNumericAttribute(UCTCombatAttributes::GetPostureAttribute()), HitData, SourceLocation, Report.SourceType, GuardAngle);
            return;
        }
        Report.DefenderLocation = Defender->GetActorLocation();
        Report.DefenderYaw = Defender->GetActorRotation().Yaw;
    }
}

FName SelectCounterRow(const UDataTable& Table, const FGameplayTagContainer& AttackTags, float RandomFraction)
{
    TArray<FName> Names = Table.GetRowNames();
    Names.Sort(FNameLexicalLess());
    TArray<TPair<FName, float>> Candidates;
    float Total = 0.f;
    FName Fallback;
    for (const FName Name : Names)
    {
        const auto* Row = Table.FindRow<FCTParryCounterRow>(Name, TEXT("Counter"), false);
        if (!Row || !FMath::IsFinite(Row->Weight) || Row->Weight <= 0.f)
        {
            continue;
        }
        if (Name == TEXT("Fallback"))
        {
            Fallback = Name;
        }
        if (Row->SwingTag.IsValid() && AttackTags.HasTagExact(Row->SwingTag))
        {
            Total += Row->Weight;
            Candidates.Emplace(Name, Total);
        }
    }
    float Pick = FMath::Clamp(RandomFraction, 0.f, 1.f) * Total;
    for (const auto& Candidate : Candidates)
    {
        if (Pick <= Candidate.Value)
        {
            return Candidate.Key;
        }
    }
    return Fallback;
}

FTransform CalculateAlignment(FVector DefenderLocation, float DefenderYaw, float Distance, float YawOffset)
{
    const FVector Forward = FRotator(0.f, DefenderYaw, 0.f).Vector();
    return FTransform(FRotator(0.f, DefenderYaw + 180.f + YawOffset, 0.f), DefenderLocation + Forward * Distance);
}

TOptional<FTransform> FindAlignment(const AActor& Victim, const AActor& Defender, const FCTParryTargetData& Data,
    const FCTParryCounterRow& Row)
{
    const ACharacter* Character = Cast<ACharacter>(&Victim);
    const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
    if (!Capsule || !Victim.GetWorld())
    {
        return {};
    }
    FCollisionQueryParams Query(SCENE_QUERY_STAT(CTParryAlignment), false, &Victim);
    Query.AddIgnoredActor(&Defender);
    const auto* DefenderCharacter = Cast<ACharacter>(&Defender);
    const auto* DefenderCapsule = DefenderCharacter ? DefenderCharacter->GetCapsuleComponent() : nullptr;
    const float Radius = Capsule->GetScaledCapsuleRadius();
    const float MinimumDistance = Radius + (DefenderCapsule ? DefenderCapsule->GetScaledCapsuleRadius() : 0.f);
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, Capsule->GetScaledCapsuleHalfHeight() - .5f);
    for (float Fraction : {1.f, .85f, .7f, .55f})
    {
        const float Distance = FMath::Max(MinimumDistance, Row.AlignDistance * Fraction);
        // Match feet when the two characters use different capsule heights.
        FVector Origin = Data.DefenderLocation;
        if (DefenderCapsule)
        {
            Origin.Z += Capsule->GetScaledCapsuleHalfHeight() - DefenderCapsule->GetScaledCapsuleHalfHeight();
        }
        const FTransform Goal = CalculateAlignment(Origin, Data.DefenderYaw, Distance, Row.AlignYawOffset);
        if (!Victim.GetWorld()->OverlapBlockingTestByChannel(Goal.GetLocation(), Goal.GetRotation(),
            Capsule->GetCollisionObjectType(), Shape, Query, FCollisionResponseParams(Capsule->GetCollisionResponseToChannels())))
        {
            return Goal;
        }
        if (Distance <= MinimumDistance)
        {
            break;
        }
    }
    return {};
}

FGameplayEventData MakeCounterEvent(AActor* Defender, AActor* Victim, const FCTHitReport& Report)
{
    FGameplayEventData Event;
    Event.Instigator = Defender;
    Event.Target = Victim;
    auto* Data = new FCTParryTargetData();
    Data->CounterRow = Report.CounterRow;
    Data->DefenderLocation = Report.DefenderLocation;
    Data->DefenderYaw = Report.DefenderYaw;
    Event.TargetData.Add(Data);
    return Event;
}

void PresentDefense(UAbilitySystemComponent& Defender, AActor* Attacker, const FCTHitData& HitData, const FCTHitReport& Report)
{
    using namespace CTGameplayTags;
    FGameplayEventData Event;
    Event.Instigator = Attacker;
    Event.Target = Defender.GetAvatarActor();
    switch (Report.Defense)
    {
    case ECTDefenseResult::Blocked:
        Event.EventTag = BlockHit;
        Event.EventMagnitude = HitData.Reaction.Strength == HitVeryHeavy ? 2.f : HitData.Reaction.Strength == HitHeavy ? 1.f : 0.f;
        break;
    case ECTDefenseResult::PerfectBlocked:
        Event.EventTag = BlockPerfect;
        break;
    case ECTDefenseResult::GuardBroken:
        Event.EventTag = BlockBreak;
        break;
    case ECTDefenseResult::Parried:
    {
        Event = MakeCounterEvent(Defender.GetAvatarActor(), Attacker, Report);
        const auto* Data = static_cast<const FCTParryTargetData*>(Event.TargetData.Get(0));
        const auto* Row = FindCounter(Report.CounterRow);
        if (!Row || !Attacker || !Defender.GetAvatarActor() || !FindAlignment(*Attacker, *Defender.GetAvatarActor(), *Data, *Row))
        {
            return;
        }
        Event.EventTag = ParrySuccess;
        break;
    }
    default:
        return;
    }
    FScopedPredictionWindow Prediction(&Defender, true);
    Defender.HandleGameplayEvent(Event.EventTag, &Event);
}

bool ApplyDefenseEffect(AActor* Source, UAbilitySystemComponent& Target, const TCHAR* EffectName,
    float PostureDamage, float HealthDamage)
{
    UAbilitySystemComponent* SourceASC = UCTHitLibrary::FindAbilitySystem(Source);
    SourceASC = SourceASC ? SourceASC : &Target;
    const FString Path = CTAssetPaths::Resolve(*FString::Printf(TEXT("Effects/%s.%s_C"), EffectName, EffectName));
    UClass* Effect = LoadClass<UGameplayEffect>(nullptr, *Path);
    const auto Spec = Effect ? SourceASC->MakeOutgoingSpec(Effect, 1.f, SourceASC->MakeEffectContext()) : FGameplayEffectSpecHandle();
    if (!Spec.IsValid())
    {
        return false;
    }
    Spec.Data->SetSetByCallerMagnitude(CTGameplayTags::PostureDamage, -FMath::Max(0.f, PostureDamage));
    Spec.Data->SetSetByCallerMagnitude(CTGameplayTags::HealthDamage, -FMath::Max(0.f, HealthDamage));
    return Target.ApplyGameplayEffectSpecToSelf(*Spec.Data).WasSuccessfullyApplied();
}

void RestoreBrokenPosture(UAbilitySystemComponent& Target)
{
    if (Target.GetNumericAttribute(UCTCombatAttributes::GetPostureAttribute()) <= 0.f)
    {
        ApplyDefenseEffect(Target.GetAvatarActor(), Target, TEXT("GE_PostureRestore"));
    }
}

void TryStagger(UAbilitySystemComponent& Target)
{
    using namespace CTGameplayTags;
    if (Target.IsOwnerActorAuthoritative() && !Target.HasMatchingGameplayTag(Counter) &&
        !Target.HasMatchingGameplayTag(Dead) &&
        Target.GetNumericAttribute(UCTCombatAttributes::GetPostureAttribute()) <= 0.f)
    {
        FGameplayEventData Event;
        Event.EventTag = Stagger;
        Event.Target = Target.GetAvatarActor();
        Target.HandleGameplayEvent(Event.EventTag, &Event);
    }
}

void TryResumeGuard(AActor* Avatar)
{
    auto* ASC = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Avatar));
    const APawn* Pawn = Cast<APawn>(Avatar);
    if (ASC && Pawn && Pawn->IsLocallyControlled() && ASC->IsInputTagHeld(CTGameplayTags::InputBlock))
    {
        FGameplayEventData Event;
        Event.EventTag = CTGameplayTags::BlockResume;
        Event.Target = Avatar;
        FScopedPredictionWindow Prediction(ASC, true);
        ASC->HandleGameplayEvent(Event.EventTag, &Event);
    }
}
}
