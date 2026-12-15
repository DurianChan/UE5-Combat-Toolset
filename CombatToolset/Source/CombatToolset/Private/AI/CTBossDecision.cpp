#include "AI/CTBossDecision.h"
#include "AI/CTCombatAI.h"
#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/CTCombatAttributes.h"
#include "Hitbox/CTHitLibrary.h"
#include "Combo/CTGA_MeleeCombo.h"
#include "CTGameplayTags.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"

EDataValidationResult UCTBossDecisionSet::IsDataValid(FDataValidationContext& Context) const
{
    Super::IsDataValid(Context);
    TSet<FName> Ids;
    for (int32 i=0; i<Phases.Num(); ++i)
    {
        const float Threshold=Phases[i].HealthRatio;
        if (!FMath::IsFinite(Threshold) || Threshold<0 || (i==0?Threshold!=1:Threshold>=Phases[i-1].HealthRatio))
            Context.AddError(FText::Format(INVTEXT("阶段 {0} 生命比例无效。首项应为一，后续必须严格递减且不低于零。"),i+1));
    }
    for (int32 i=0; i<Patterns.Num(); ++i)
    {
        const auto& P=Patterns[i];
        if (P.Id.IsNone() || Ids.Contains(P.Id))
            Context.AddError(FText::Format(INVTEXT("招式数组第 {0} 项标识为空或重复。"),i+1));
        Ids.Add(P.Id);
        if (P.Inputs.IsEmpty() || P.Inputs[0]==ECTBossInput::Stop)
            Context.AddError(FText::Format(INVTEXT("招式 {0} 需要轻击或重击作为起手。"),FText::FromName(P.Id)));
        if (P.MinPhase<1 || P.MinPhase>FMath::Max(Phases.Num(),1) || (P.MaxPhase && P.MaxPhase<P.MinPhase))
            Context.AddError(FText::Format(INVTEXT("招式 {0} 的阶段区间不可达。"),FText::FromName(P.Id)));
        if (P.MinRange<0 || P.MaxRange<P.MinRange || P.Weight<0 || P.Cooldown<0)
            Context.AddError(FText::Format(INVTEXT("招式 {0} 的距离区间、权重或冷却无效。"),FText::FromName(P.Id)));
    }
    return Context.GetNumErrors()?EDataValidationResult::Invalid:EDataValidationResult::Valid;
}
#endif

int32 UCTCombatDecisionPolicy::SelectPhase_Implementation(const FCTDecisionContext&, int32 HighestPhase) const
{
    return HighestPhase;
}

float UCTCombatDecisionPolicy::ModifyTargetPreference_Implementation(APawn*, float, bool) const
{
    return 0;
}

ECTBossTactic UCTCombatDecisionPolicy::ResolveReaction_Implementation(const FCTDecisionContext&) const
{
    return ECTBossTactic::Default;
}

ECTBossTactic UCTCombatDecisionPolicy::ChooseTactic_Implementation(const FCTDecisionContext&) const
{
    return ECTBossTactic::Default;
}

TArray<FCTActionPreference> UCTCombatDecisionPolicy::ModifyActionPreferences_Implementation(
    const FCTDecisionContext&, const TArray<FName>&) const
{
    return {};
}

ECTBossInput UCTCombatDecisionPolicy::ChooseFollowUp_Implementation(
    const FCTDecisionContext&, ECTBossInput Planned, bool, bool) const
{
    return Planned;
}

int32 UCTBossDecisionSet::ResolvePhase(int32 Current, float Health) const
{
    for (int32 i=Current+1; i<Phases.Num(); ++i)
        if (Health<=Phases[i].HealthRatio) Current=i;
    return Current;
}

float UCTBossDecisionSet::Score(const FCTBossPattern& P, const FCTDecisionContext& C,
    bool Counter, double CooldownLeft, FString& Reason) const
{
    Reason.Reset();
    if (P.Id.IsNone() || P.Inputs.IsEmpty() || P.Inputs[0]==ECTBossInput::Stop) Reason=TEXT("Invalid");
    else if (P.bCounter!=Counter) Reason=TEXT("Pool");
    else if (C.Phase<P.MinPhase || (P.MaxPhase>0 && C.Phase>P.MaxPhase)) Reason=TEXT("Phase");
    else if (C.Distance<P.MinRange || C.Distance>P.MaxRange) Reason=TEXT("Range");
    else if (CooldownLeft>0) Reason=TEXT("Cooldown");
    if (!Reason.IsEmpty()) return 0;
    float Value=P.Weight;
    if (C.PreviousAction==P.Id) Value*=RepeatScale;
    if (P.Inputs.Num()>1 && Phases.IsValidIndex(C.Phase-1)) Value*=Phases[C.Phase-1].ChainWeight;
    if (FMath::IsFinite(Value) && Value>0) return Value;
    Reason=TEXT("Weight");
    return 0;
}

FCTDecisionContext UCTCombatAIComponent::GetDecisionSnapshot() const
{
    FCTDecisionContext C;
    const double Now=GetWorld()?GetWorld()->GetTimeSeconds():0;
    C.Phase=PhaseIndex+1;
    C.Blocks=Now<BlockExpiry?Blocks:0;
    C.PerfectBlocksAgainstMe=Now<PerfectUntil?PerfectCount:0;
    C.PreviousAction=LastPattern;
    C.Tactic=Tactic;
    auto Ratio=[](const UAbilitySystemComponent* System, FGameplayAttribute Value, FGameplayAttribute Max)
    {
        if (!System || System->GetNumericAttribute(Max)<=0) return 1.f;
        return FMath::Clamp(System->GetNumericAttribute(Value)/System->GetNumericAttribute(Max),0.f,1.f);
    };
    using Attr=UCTCombatAttributes;
    C.HealthRatio=Ratio(ASC.Get(),Attr::GetHealthAttribute(),Attr::GetMaxHealthAttribute());
    C.PostureRatio=Ratio(ASC.Get(),Attr::GetPostureAttribute(),Attr::GetMaxPostureAttribute());
    if (Target.IsValid())
    {
        C.Distance=GetOwner()->GetDistanceTo(Target.Get());
        C.TargetPostureRatio=Ratio(UCTHitLibrary::FindAbilitySystem(Target.Get()),Attr::GetPostureAttribute(),Attr::GetMaxPostureAttribute());
    }
    return C;
}

double UCTCombatAIComponent::RecoverySeconds() const
{
    if (DebugMode!=ECTAIMode::Normal || !Profile) return Interval;
    if (const auto* Set=Profile->DecisionSet.Get())
        return Profile->Recovery*(Set->Phases.IsValidIndex(PhaseIndex)?Set->Phases[PhaseIndex].RecoveryScale:1.f);
    return Profile->Recovery*(bPhaseTwo?.65:1.);
}

void UCTCombatAIComponent::UpdateStrategy(double Now)
{
    const auto* Set=Profile->DecisionSet.Get();
    if (!Set || !Policy || DebugMode!=ECTAIMode::Normal) return;
    const auto C=GetDecisionSnapshot();
    const int32 Highest=Set->ResolvePhase(PhaseIndex,C.HealthRatio);
    int32 Next=PhaseIndex;
    if (Highest>PhaseIndex)
    {
        const int32 Selected=Policy->SelectPhase(C,Highest+1);
        if (Selected>PhaseIndex+1 && Selected<=Highest+1) Next=Selected-1;
    }
    if (Next!=PhaseIndex)
    {
        PhaseIndex=Next;
        bPhaseTwo=Next>0;
        TacticUntil=0;
    }
    if (!Target.IsValid() || Now<TacticUntil) return;
    Tactic=Policy->ChooseTactic(GetDecisionSnapshot());
    TacticUntil=Now+FMath::Max(.05f,Set->TacticSeconds);
    if (Tactic==ECTBossTactic::Retreat || (Set->RetreatAfter>0 && C.PerfectBlocksAgainstMe>=Set->RetreatAfter))
    {
        bRetreat=true;
        PerfectCount=0;
    }
}

bool UCTCombatAIComponent::PickPattern(bool CounterAttack)
{
    const auto* Set=Profile->DecisionSet.Get();
    if (!Set || !Policy) return false;
    const auto Context=GetDecisionSnapshot();
    const double Now=GetWorld()->GetTimeSeconds();
    TArray<FName> Candidates;
    TArray<int32> Indices;
    TArray<double> Weights;
    const auto* Table=UCTGA_MeleeCombo::FindLoadedTable(GetOwner());
    FGameplayTagContainer OwnedTags;
    ASC->GetOwnedGameplayTags(OwnedTags);
    const bool Light=Table && !FCTAttackRow::ResolveEntry(*Table,CTGameplayTags::InputLight,OwnedTags).IsNone();
    const bool Heavy=Table && !FCTAttackRow::ResolveEntry(*Table,CTGameplayTags::InputHeavy,OwnedTags).IsNone();
    DecisionTrace.Reset();
    for (int32 i=0; i<Set->Patterns.Num(); ++i)
    {
        const auto& P=Set->Patterns[i];
        FString Reason;
        const float Weight=Set->Score(P,Context,CounterAttack,Cooldowns.FindRef(P.Id)-Now,Reason);
        if (Weight<=0 || Candidates.Contains(P.Id))
        {
            DecisionTrace+=P.Id.ToString()+TEXT("=")+(Weight>0?TEXT("Duplicate"):Reason)+TEXT(" ");
            continue;
        }
        if (P.Inputs[0]==ECTBossInput::Light?!Light:!Heavy)
        {
            DecisionTrace+=P.Id.ToString()+TEXT("=MissingEntry ");
            continue;
        }
        Candidates.Add(P.Id);
        Indices.Add(i);
        Weights.Add(Weight);
    }
    const auto Changes=Policy->ModifyActionPreferences(Context,Candidates);
    double Total=0;
    for (int32 i=0; i<Candidates.Num(); ++i)
    {
        const auto* Change=Changes.FindByPredicate([&](const auto& V){return V.Id==Candidates[i];});
        if (Change && FMath::IsFinite(Change->Multiplier)) Weights[i]*=FMath::Max(0.f,Change->Multiplier);
        Total+=Weights[i];
        DecisionTrace+=FString::Printf(TEXT("%s=%.2f "),*Candidates[i].ToString(),Weights[i]);
    }
    if (Total<=0) return false;
    double Roll=Random.FRand()*Total;
    for (int32 i=0; i<Weights.Num(); ++i)
    {
        Roll-=Weights[i];
        if (Roll>=0) continue;
        const auto& P=Set->Patterns[Indices[i]];
        const bool Handled=Execute(P.Inputs[0]==ECTBossInput::Heavy?ECTAIAction::Heavy:ECTAIAction::Light);
        if (Committed.IsValid() && ActiveRequest.IsValid())
        {
            LastPattern=P.Id;
            PatternIndex=Indices[i];
            InputIndex=1;
            Remaining=P.Inputs.Num()-1;
            Cooldowns.Add(P.Id,Now+P.Cooldown);
            DecisionTrace+=TEXT("Selected=")+P.Id.ToString();
        }
        return Handled;
    }
    return false;
}
