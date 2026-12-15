#include "AI/CTCombatAI.h"
#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/CTCombatAttributes.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "CTGameplayTags.h"
#include "Combo/CTGA_MeleeCombo.h"
#include "Defense/CTDefenseTypes.h"
#include "Dodge/CTGA_Dodge.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Equipment/CTEquipmentComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Hitbox/CTHitLibrary.h"
#include "LockOn/CTLockOnLibrary.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"

namespace CTAI
{
    using namespace CTGameplayTags;
    TArray<FGameplayTag> Events() { return {BlockHit, CombatHit, CombatDamaged, InputBufferBegin}; }
    bool CanFinish(const AActor* Attacker, const AActor* Victim)
    {
        const auto* System=Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Victim));
        return System && System->IsExecutionCandidate(Attacker);
    }

    bool Has(const AActor* Actor, FGameplayTag Tag)
    {
        auto* System = UCTHitLibrary::FindAbilitySystem(Actor);
        return System && System->HasMatchingGameplayTag(Tag);
    }
}

int32 UCTCombatEncounterSubsystem::Count(FName Group, const AActor* Target) const
{
    int32 N=0;
    for (const auto& T:Tickets)
        if (T.Agent.IsValid() && T.Group==Group && T.Id && (!Target || Target==T.Target.Get())) ++N;
    return N;
}

void UCTCombatEncounterSubsystem::SetLimits(FName Group,int32 Total,int32 Players,int32 Companions)
{
    Limits.Add(Group,FIntVector(Total,Players,Companions));
}

void UCTCombatEncounterSubsystem::Remove(UCTCombatAIComponent* Agent,uint64 Id)
{
    Tickets.RemoveAll([&](const FTicket& T){return !T.Agent.IsValid() || (T.Agent==Agent && T.Id==Id);});
}

bool UCTCombatEncounterSubsystem::HasCapacity(const UCTCombatAIComponent* Agent,const AActor* TargetActor) const
{
    const FName Group=Agent->EncounterId;
    const auto* R=Agent->Rules ? Agent->Rules.Get() : GetDefault<UCTEncounterRules>();
    const auto* Override=Limits.Find(Group);
    const FIntVector Caps=Override ? *Override : FIntVector(R->Total,R->PerPlayer,R->PerCompanion);
    const auto* Pawn=Cast<APawn>(TargetActor);
    return Count(Group)<Caps.X && GetWorld()->GetTimeSeconds()>=NextStart.FindRef(Group) &&
        Count(Group,TargetActor)<(Pawn && Pawn->IsPlayerControlled()?Caps.Y:Caps.Z);
}

uint64 UCTCombatEncounterSubsystem::Acquire(UCTCombatAIComponent* Agent,AActor* Target)
{
    const double Now=GetWorld()->GetTimeSeconds();
    const FName Group=Agent->EncounterId;
    const auto* R=Agent->Rules ? Agent->Rules.Get() : GetDefault<UCTEncounterRules>();
    if (!Limits.Contains(Group)) SetLimits(Group,R->Total,R->PerPlayer,R->PerCompanion);
    const auto Caps=Limits.FindChecked(Group);
    Tickets.RemoveAll([&](const FTicket& T){
        return !T.Agent.IsValid() || (!T.Id && (!T.Target.IsValid() || Now-T.Seen>.35 ||
            (T.Agent==Agent && (T.Target!=Target || T.Group!=Group))));
    });
    auto* Entry=Tickets.FindByPredicate([&](const FTicket& T){return T.Agent==Agent;});
    if (!Entry) Entry=&Tickets.Add_GetRef({Agent,Target,Group,0,Now});
    Entry->Seen=Now;
    if (Entry->Id) return Entry->Target==Target ? Entry->Id : 0;
    if (Count(Group)>=Caps.X || Now<NextStart.FindRef(Group)) return 0;
    // FIFO among eligible targets. A saturated target cannot block another lane.
    for (auto& T:Tickets)
    {
        if (T.Group!=Group || T.Id) continue;
        const auto* Pawn=Cast<APawn>(T.Target.Get());
        if (Count(Group,T.Target.Get()) >= (Pawn && Pawn->IsPlayerControlled()?Caps.Y:Caps.Z)) continue;
        if (&T!=Entry) return 0;
        NextStart.Add(Group,Now+StartGaps.FindOrAdd(Group,FMath::Max(0.f,R->StartGap)));
        return T.Id=++Serial;
    }
    return 0;
}

void ACTCombatAIController::OnPossess(APawn* Controlled)
{
    Super::OnPossess(Controlled);
    if (auto* AI=Controlled->FindComponentByClass<UCTCombatAIComponent>()) AI->Start(this);
}

void ACTCombatAIController::OnUnPossess()
{
    if (APawn* Controlled=GetPawn())
        if (auto* AI=Controlled->FindComponentByClass<UCTCombatAIComponent>()) AI->Stop();
    SetGenericTeamId(FGenericTeamId::NoTeam);
    Super::OnUnPossess();
}

UCTBTTask_Combat::UCTBTTask_Combat()
{
    bNotifyTick=true;
    bTickIntervals=true;
}

EBTNodeResult::Type UCTBTTask_Combat::ExecuteTask(UBehaviorTreeComponent& Owner,uint8* Memory)
{
    APawn* Pawn=Owner.GetAIOwner()?Owner.GetAIOwner()->GetPawn():nullptr;
    auto* AI=Pawn?Pawn->FindComponentByClass<UCTCombatAIComponent>():nullptr;
    if (AI && !AI->Evaluate(Branch)) return EBTNodeResult::Failed;
    SetNextTickTime(Memory,.05f);
    return EBTNodeResult::InProgress;
}

void UCTBTTask_Combat::TickTask(UBehaviorTreeComponent& Owner,uint8*,float)
{
    FinishLatentTask(Owner,EBTNodeResult::Succeeded);
}

void UCTCombatAIComponent::BeginPlay()
{
    Super::BeginPlay();
    if (auto* Pawn=Cast<APawn>(GetOwner())) Start(Cast<ACTCombatAIController>(Pawn->GetController()));
}

void UCTCombatAIComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    Stop();
    Super::EndPlay(Reason);
}

void UCTCombatAIComponent::Start(AAIController* Controller)
{
    if (!Controller || !HasBegunPlay() || !GetOwner()->HasAuthority() || Brain==Controller) return;
    if (!Tree || !Profile) { Status=TEXT("Missing tree/profile"); return; }
    ASC=GetOwner()->FindComponentByClass<UCTAbilitySystemComponent>();
    if (!ASC.IsValid()) return;
    Brain=Controller;
    if (const auto* Set=Profile->DecisionSet.Get())
    {
        UClass* Class=Set->PolicyClass.Get();
        if (!Class || Class->HasAnyClassFlags(CLASS_Abstract)) Class=UCTCombatDecisionPolicy::StaticClass();
        Policy=NewObject<UCTCombatDecisionPolicy>(this,Class);
    }
    Home=GetOwner()->GetActorLocation();
    Goal=Home;
    LastSeen=Home;
    Random.Initialize(Seed+int32(GetTypeHash(GetOwner()->GetName())));
    if (Profile->Role==ECTAIRole::Companion) ASC->TeamId=FGenericTeamId(1);
    Controller->SetGenericTeamId(ASC->TeamId);
    ASC->InitializeAbilitySystem(GetOwner(),GetOwner());
    ASC->AbilityActivatedCallbacks.AddUObject(this,&ThisClass::Activated);
    ASC->OnAbilityEnded.AddUObject(this,&ThisClass::Ended);
    for (auto Tag:CTAI::Events())
        ASC->GenericGameplayEventCallbacks.FindOrAdd(Tag).AddUObject(this,&ThisClass::Event);
    if (!Controller->RunBehaviorTree(Tree)) Status=TEXT("Failed to start BT");
}

void UCTCombatAIComponent::Stop()
{
    if (Brain.IsValid())
    {
        Brain->StopMovement();
        Brain->ClearFocus(EAIFocusPriority::Gameplay);
        if (auto* B=Brain->GetBrainComponent()) B->StopLogic(TEXT("AI detached"));
    }
    if (ASC.IsValid())
    {
        Guard(false);
        ASC->SetLooseGameplayTagCount(CTGameplayTags::AICircling,0,EGameplayTagReplicationState::TagOnly);
        ASC->AbilityActivatedCallbacks.RemoveAll(this);
        ASC->OnAbilityEnded.RemoveAll(this);
        ActiveRequest.Reset();
        for (auto Tag:CTAI::Events())
            if (auto* D=ASC->GenericGameplayEventCallbacks.Find(Tag)) D->RemoveAll(this);
        if (Committed.IsValid() || Lease)
        {
            FGameplayTagContainer Tags(CTGameplayTags::AbilityAttack);
            Tags.AddTag(CTGameplayTags::AbilityParry);
            ASC->CancelAbilities(&Tags);
        }
    }
    Release();
    Policy=nullptr;
    PhaseIndex=PerfectCount=0;
    PerfectUntil=TacticUntil=0;
    Tactic=ECTBossTactic::Default;
    Cooldowns.Reset();
    LastPattern=NAME_None;
    DecisionTrace.Reset();
    Brain.Reset();
    ASC.Reset();
    Target.Reset();
    Threat.Reset();
    bPhaseTwo=bReturning=bSawSwing=bReact=bRetreat=bStep=false;
    Blocks=0;
    Ready=GuardUntil=NextScan=NextMove=InvestigateUntil=0;
}

void UCTCombatAIComponent::Release()
{
    if (GetWorld())
        if (auto* Pool=GetWorld()->GetSubsystem<UCTCombatEncounterSubsystem>())
        {
            Pool->Remove(this,Lease);
            Pool->Positions.Remove(this);
        }
    PatternIndex=INDEX_NONE;
    Lease=0;
    Remaining=0;
    Committed.Reset();
}

void UCTCombatAIComponent::SetRoleProfile(UCTCombatAIProfile* NewProfile, APawn* NewLeader)
{
    if (!NewProfile || !GetOwner()->HasAuthority()) return;
    auto* Controller=Brain.Get();
    Stop();
    Profile=NewProfile;
    Leader=NewLeader;
    if (auto* System=GetOwner()->FindComponentByClass<UCTAbilitySystemComponent>())
        System->TeamId=FGenericTeamId(Profile->Role==ECTAIRole::Companion?1:2);
    Start(Controller);
}

void UCTCombatAIComponent::SetMode(ECTAIMode Mode)
{
    DebugMode=Mode;
    bStep=Mode==ECTAIMode::SingleAction;
}

void UCTCombatAIComponent::Step()
{
    bStep=true;
}

bool UCTCombatAIComponent::CanCounter(const AActor* Other) const
{
    return !Brain.IsValid() || (Committed==Other && (!Profile->bUseTokens || Lease));
}

void UCTCombatAIComponent::Activated(UGameplayAbility* Ability)
{
    if (!Ability || !Committed.IsValid()) return;
    const auto& Tags=Ability->GetAssetTags();
    if (Tags.HasTag(CTGameplayTags::AbilityAttack) || Tags.HasTag(CTGameplayTags::AbilityParry))
        ActiveRequest=Ability;
}

void UCTCombatAIComponent::Ended(const FAbilityEndedData& Data)
{
    if (!ActiveRequest.IsValid() || ActiveRequest.Get()!=Data.AbilityThatEnded) return;
    LastResult=FString::Printf(TEXT("#%d %s %s"),RequestId,*GetNameSafe(ActiveRequest.Get()),
        Data.bWasCancelled?TEXT("cancelled"):TEXT("ended"));
    ActiveRequest.Reset();
    Release();
    Ready=GetWorld()->GetTimeSeconds()+RecoverySeconds();
    NextScan=0;
}

void UCTCombatAIComponent::Event(const FGameplayEventData* Data)
{
    using namespace CTGameplayTags;
    if (!Data || !ASC.IsValid()) return;
    LastEvent=Data->EventTag;
    const double Now=GetWorld()->GetTimeSeconds();
    if (Data->EventTag==CombatDamaged)
    {
        Threat=const_cast<AActor*>(Data->Instigator.Get());
        ThreatUntil=Now+3;
        NextScan=0;
    }
    if (Data->EventTag==BlockHit && Data->Instigator.Get()==Target.Get())
    {
        Blocks=Now>BlockExpiry?1:Blocks+1;
        BlockExpiry=Now+(Profile->DecisionSet?Profile->DecisionSet->MemorySeconds:3.f);
    }
    if (Data->EventTag==CombatHit && Data->Target.Get()==Target.Get())
    {
        for (int32 i=0;i<Data->TargetData.Num();++i)
        {
            const auto* D=Data->TargetData.Get(i);
            if (!D || D->GetScriptStruct()!=FCTDefenseHitData::StaticStruct()) continue;
            const bool Perfect=static_cast<const FCTDefenseHitData*>(D)->Result==ECTDefenseResult::PerfectBlocked;
            if (const auto* Set=Profile->DecisionSet.Get())
            {
                PerfectCount=Perfect?(Now<PerfectUntil?PerfectCount+1:1):0;
                PerfectUntil=Now+Set->MemorySeconds;
                TacticUntil=0;
                break;
            }
            if (Perfect) bRetreat=true;
        }
    }
    if (Data->EventTag==InputBufferBegin && Remaining>0 && DebugMode==ECTAIMode::Normal &&
        Committed.IsValid() && UCTLockOnLibrary::IsEligibleTarget(GetOwner(),Committed.Get()) &&
        GetOwner()->GetDistanceTo(Committed.Get())<=Profile->Reach)
    {
        if (CTAI::CanFinish(GetOwner(),Committed.Get())) { Remaining=0; return; }
        const auto* Combo=Cast<UCTGA_MeleeCombo>(ASC->GetAnimatingAbility());
        if (!Combo || LastComboStep==Combo->GetComboStepSerial()) return;
        LastComboStep=Combo->GetComboStepSerial();
        FGameplayTag Input=InputHeavy;
        if (const auto* Set=Profile->DecisionSet.Get())
        {
            if (!Policy || !Set->Patterns.IsValidIndex(PatternIndex)) { Remaining=0; return; }
            const auto& P=Set->Patterns[PatternIndex];
            if (P.Id!=LastPattern || !P.Inputs.IsValidIndex(InputIndex)) { Remaining=0; return; }
            const bool Light=!Combo->ResolveComboInput(InputLight,ECTComboInput::Advance).IsNone();
            const bool Heavy=!Combo->ResolveComboInput(InputHeavy,ECTComboInput::Advance).IsNone();
            const auto Next=Policy->ChooseFollowUp(GetDecisionSnapshot(),P.Inputs[InputIndex++],Light,Heavy);
            if (Next==ECTBossInput::Light && Light) Input=InputLight;
            else if (Next!=ECTBossInput::Heavy || !Heavy) { Remaining=0; return; }
        }
        --Remaining;
        // The ASC callback can run before the combo action has opened its buffer.
        // Submit after event dispatch, only for the same live request and step.
        GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,
            [this,Input,Request=RequestId,Step=LastComboStep]()
        {
            if (!ASC.IsValid() || !Profile || DebugMode!=ECTAIMode::Normal || Request!=RequestId ||
                !Committed.IsValid() || !UCTLockOnLibrary::IsEligibleTarget(GetOwner(),Committed.Get()) ||
                GetOwner()->GetDistanceTo(Committed.Get())>Profile->Reach || CTAI::CanFinish(GetOwner(),Committed.Get())) return;
            const auto* Current=Cast<UCTGA_MeleeCombo>(ASC->GetAnimatingAbility());
            if (!Current || Current!=ActiveRequest.Get() || Current->GetComboStepSerial()!=Step) return;
            ASC->AbilityInputTagPressed(Input);
            ASC->AbilityInputTagReleased(Input);
        }));
    }
}

void UCTCombatAIComponent::Guard(bool Hold)
{
    using namespace CTGameplayTags;
    if (Hold && !bGuard && GetWorld()->GetTimeSeconds()-LastGuardAttempt>.15)
    {
        LastGuardAttempt=GetWorld()->GetTimeSeconds();
        ASC->AbilityInputTagPressed(InputBlock);
        bGuard=true;
    }
    else if (!Hold && bGuard)
    {
        ASC->AbilityInputTagReleased(InputBlock);
        bGuard=false;
    }
}

bool UCTCombatAIComponent::Report(const FString& Message)
{
    Status=Message;
    if (Brain.IsValid() && Brain->GetBlackboardComponent())
    {
        auto* BB=Brain->GetBlackboardComponent();
        BB->SetValueAsObject(TEXT("Target"),Target.Get());
        BB->SetValueAsString(TEXT("Status"),Status);
    }
#if !UE_BUILD_SHIPPING
    if (bShowDebug && ASC.IsValid())
    {
        auto* Pool=GetWorld()->GetSubsystem<UCTCombatEncounterSubsystem>();
        DrawDebugString(GetWorld(),FVector(0,0,135),FString::Printf(TEXT("Team %d %s %s\n%s lease %llu active %d/%d"),
            ASC->TeamId.GetId(),*FString::Printf(TEXT("P%d"),Policy?PhaseIndex+1:(bPhaseTwo?2:1)),*GetNameSafe(Target.Get()),*Status,Lease,
            Pool->Count(EncounterId),Pool->Count(EncounterId,Target.Get())),GetOwner(),FColor::Yellow,.06f);
    }
#endif
    return true;
}
void UCTCombatAIComponent::Scan(double Now)
{
    auto* Self=GetOwner();
    auto* Pool=GetWorld()->GetSubsystem<UCTCombatEncounterSubsystem>();
    const bool Ally=Profile->Role==ECTAIRole::Companion;
    APawn* Best=nullptr;
    float Score=MAX_flt;
    bool BestFinish=false;
    if (!IsValid(Leader) || CTAI::Has(Leader,CTGameplayTags::Dead)) Leader=nullptr;
    for (TActorIterator<APawn> It(GetWorld());It;++It)
    {
        APawn* P=*It;
        const float Distance=Self->GetDistanceTo(P);
        if (Ally && !Leader && P->IsPlayerControlled() && !CTAI::Has(P,CTGameplayTags::Dead) &&
            UCTHitLibrary::GetTeamAttitude(Self,P)==ETeamAttitude::Friendly) Leader=P;
        if (FixedTarget && P!=FixedTarget) continue;
        if (Distance>Profile->Sight || !UCTLockOnLibrary::IsEligibleTarget(Self,P) || !Brain->LineOfSightTo(P)) continue;
        float Value=Distance+(Target==P?-200.f:0.f)+Pool->Count(EncounterId,P)*350.f;
        if (P==Threat.Get() && Now<ThreatUntil) Value-=500;
        if (Ally && Leader)
        {
            if (auto* Enemy=P->FindComponentByClass<UCTCombatAIComponent>(); Enemy && Enemy->GetTarget()==Leader)
                Value-=500;
            Value+=Leader->GetDistanceTo(P)*.5f;
        }
        if (Policy && DebugMode==ECTAIMode::Normal)
        {
            const float Bonus=Policy->ModifyTargetPreference(P,Distance,Target==P);
            if (FMath::IsFinite(Bonus)) Value-=Bonus;
        }
        const bool Finish=DebugMode==ECTAIMode::Normal && CTAI::CanFinish(Self,P);
        if ((Finish && !BestFinish) || (Finish==BestFinish && Value<Score))
        {
            Score=Value;
            Best=P;
            BestFinish=Finish;
        }
    }
    if (!BestFinish && Target.IsValid() && Now<NextTargetChange && !FixedTarget &&
        UCTLockOnLibrary::IsEligibleTarget(Self,Target.Get()) && Brain->LineOfSightTo(Target.Get()) &&
        Self->GetDistanceTo(Target.Get())<Profile->Sight) Best=Target.Get();
    if (Target!=Best)
    {
        Release();
        Blocks=PerfectCount=0;
        TacticUntil=0;
        Tactic=ECTBossTactic::Default;
        bReact=bSawSwing=bRetreat=false;
        Target=Best;
        NextTargetChange=Now+1.0;
        NextMove=0;
    }
    if (Best)
    {
        LastSeen=Best->GetActorLocation();
        InvestigateUntil=Now+2;
    }
}

bool UCTCombatAIComponent::Move(FVector Location,float Radius)
{
    const double Now=GetWorld()->GetTimeSeconds();
    if (Now<NextMove && FVector::DistSquared2D(Location,Goal)<10000) return true;
    NextMove=Now+.5;
    Goal=Location;
    if (Brain->MoveToLocation(Goal,Radius,false,true,true,true,nullptr,false)==EPathFollowingRequestResult::Failed)
    {
        Report(TEXT("No path"));
        NextMove=0;
        return false;
    }
    return true;
}

void UCTCombatAIComponent::Circle()
{
    bCircleRequested=true;
    const double Now=GetWorld()->GetTimeSeconds();
    if (Now<NextMove) return;
    auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    if (!Nav) { Report(TEXT("Missing navigation")); return; }
    auto& Points=GetWorld()->GetSubsystem<UCTCombatEncounterSubsystem>()->Positions;
    const auto Center=Target->GetActorLocation();
    FVector Direction=(GetOwner()->GetActorLocation()-Center).GetSafeNormal2D();
    if (Direction.IsNearlyZero()) Direction=FVector::ForwardVector;
    Points.Remove(this);
    for (int i=0;i<12;++i)
    {
        FNavLocation Point;
        const float Angle=(i%2?1:-1)*(40+(i%6)/2*15);
        if (!Nav->ProjectPointToNavigation(Center+Direction.RotateAngleAxis(Angle,FVector::UpVector)*
            (Profile->Reach+(i<6?100:180)),Point)) continue;
        bool Free=true;
        for (const auto& Pair:Points)
            if (Pair.Key.IsValid() && Pair.Key.Get()!=this && FVector::Dist2D(Pair.Value,Point.Location)<105) Free=false;
        if (!Free || FVector::Dist2D(Point.Location,Center)<Profile->Reach ||
            FVector::Dist2D(Point.Location,GetOwner()->GetActorLocation())<80 || !Move(Point.Location,25)) continue;
        Points.Add(this,Point.Location);
        NextMove=Now+.35;
        return;
    }
    NextMove=Now+.4;
}

bool UCTCombatAIComponent::Execute(ECTAIAction Choice)
{
    using namespace CTGameplayTags;
    const double Now=GetWorld()->GetTimeSeconds();
    const bool Parry=Choice==ECTAIAction::Parry;
    const bool Block=Choice==ECTAIAction::Block;
    auto* Pool=GetWorld()->GetSubsystem<UCTCombatEncounterSubsystem>();
    if (Block || Parry)
    {
        Brain->StopMovement();
        Guard(true);
        if (Block || !ASC->HasMatchingGameplayTag(Blocking))
        {
            if (DebugMode==ECTAIMode::SingleAction && Block && ASC->HasMatchingGameplayTag(Blocking)) bStep=false;
            return Report(TEXT("Guard"));
        }
    }
    if (Now<Ready) return Report(TEXT("Recovery"));
    if (Choice==ECTAIAction::Dodge)
    {
        Guard(false);
        Brain->StopMovement();
        FGameplayEventData Data;
        Data.Instigator=Data.Target=GetOwner();
        Data.EventTag=InputDodge;
        auto* D=new FCTDodgeInputTargetData();
        D->FacingYaw=GetOwner()->GetActorRotation().Yaw;
        D->MoveInput=-GetOwner()->GetActorForwardVector().GetSafeNormal2D();
        D->bStrafe=true;
        Data.TargetData.Add(D);
        const bool Started=ASC->HandleGameplayEvent(InputDodge,&Data)>0;
        Ready=Now+(Started?(DebugMode==ECTAIMode::Normal?Profile->DodgeRecovery:Interval):.3);
        if (Started) bStep=false;
        return Report(Started?TEXT("Dodge"):TEXT("Dodge rejected"));
    }
    if (Profile->bUseTokens)
    {
        Lease=Pool->Acquire(this,Target.Get());
        if (!Lease)
        {
            Report(TEXT("Waiting for token"));
            if (!Parry && DebugMode==ECTAIMode::Normal) Circle();
            return true;
        }
    }
    Pool->Positions.Remove(this);
    Brain->StopMovement();
    if (!Parry) Guard(false);
    ++RequestId;
    Committed=Target.Get();
    const FGameplayTag Tag=Parry?InputParry.GetTag():(Choice==ECTAIAction::Heavy?InputHeavy.GetTag():InputLight.GetTag());
    ASC->AbilityInputTagPressed(Tag);
    ASC->AbilityInputTagReleased(Tag);
    if (!ASC->HasMatchingGameplayTag(Parry?Parrying:StateAttacking))
    {
        Release();
        Ready=Now+.25;
        LastResult=TEXT("GA rejected: ")+Tag.ToString();
        return Report(LastResult);
    }
    bStep=bReact=false;
    if (!Parry)
    {
        LastComboStep=MAX_uint32;
        Remaining=DebugMode==ECTAIMode::Normal?FMath::Max(0,Profile->MaxStrikes-1):0;
        Blocks=0;
    }
    return Report(Tag.ToString());
}

bool UCTCombatAIComponent::Evaluate(ECTAIBranch Branch)
{
    bCircleRequested=false;
    const bool Selected=EvaluateBranch(Branch);
    // Only the winning selector branch changes locomotion, including ticks
    // where Circle reuses the current path.
    if (Selected && ASC.IsValid() && ASC->HasMatchingGameplayTag(CTGameplayTags::AICircling)!=bCircleRequested)
        ASC->SetLooseGameplayTagCount(CTGameplayTags::AICircling,bCircleRequested?1:0,EGameplayTagReplicationState::TagOnly);
    return Selected;
}

bool UCTCombatAIComponent::EvaluateBranch(ECTAIBranch Branch)
{
    using namespace CTGameplayTags;
    using B=ECTAIBranch;
    using M=ECTAIMode;
    using A=ECTAIAction;
    if (!Brain.IsValid() || !ASC.IsValid() || !Profile) return true;
    auto* Self=GetOwner();
    const double Now=GetWorld()->GetTimeSeconds();
    auto Has=[&](FGameplayTag Tag){return ASC->HasMatchingGameplayTag(Tag);};
    const bool Ally=Profile->Role==ECTAIRole::Companion;
    const bool Boss=Profile->Role==ECTAIRole::Boss;
#if UE_BUILD_SHIPPING
    DebugMode=M::Normal;
    FixedTarget=nullptr;
#endif
    const bool Debug=DebugMode!=M::Normal;
    if (Branch==B::Control)
    {

        if (Previous!=DebugMode)
        {
            Guard(false);
            bStep=DebugMode==M::SingleAction;
            bReact=false;
            Ready=NextScan=GuardUntil=0;
            Remaining=0;
            Previous=DebugMode;
        }
        if (Brain->GetGenericTeamId()!=ASC->TeamId)
        {
            Brain->SetGenericTeamId(ASC->TeamId);
            Target.Reset();
            Threat.Reset();
            Remaining=0;
            NextScan=0;
        }
        if (Has(Dead))
        {
            Guard(false);
            Release();
            Brain->StopMovement();
            Brain->ClearFocus(EAIFocusPriority::Gameplay);
            return Report(TEXT("Dead"));
        }
        // Keep the encounter slot through the paired animation.
        if (ASC->IsExecuting() && Committed.IsValid()) return Report(TEXT("Executing"));
        if (Has(Staggered) || Has(Counter))
        {
            Guard(false);
            Release();
            Brain->StopMovement();
            Brain->ClearFocus(EAIFocusPriority::Gameplay);
            return Report(TEXT("Paired action or stagger"));
        }
        if (ActiveRequest.IsValid() || Has(StateAttacking) || Has(Parrying))
        {
            if (!Committed.IsValid()) Remaining=0;
            return Report(Has(StateAttacking)?TEXT("Attack"):TEXT("Parry"));
        }
        if (Lease || !Committed.IsExplicitlyNull())
        {
            Release();
            Ready=Now+RecoverySeconds();
            NextScan=0;
        }
        if (Has(HitReactLocked) || Has(DodgeLocked) || Has(BlockBroken))
        {
            Guard(false);
            Brain->StopMovement();
            return Report(TEXT("GA control"));
        }
        if (ASC->TeamId==FGenericTeamId::NoTeam || DebugMode==M::Passive)
        {
            Guard(false);
            Release();
            Brain->StopMovement();
            Brain->ClearFocus(EAIFocusPriority::Gameplay);
            return Report(DebugMode==M::Passive?TEXT("Passive"):TEXT("Missing team"));
        }
        if (bGuard && !Has(Blocking) && Now>=ASC->GetGuardBrokenUntil()) Guard(false);
        // Counter temporarily blocks new locks. Keep an existing player focus for movement only.
        const bool TrackCounter=!Debug && Target.IsValid() && Target->IsPlayerControlled() &&
            CTAI::Has(Target.Get(),Counter) && Self->GetDistanceTo(Target.Get())<=Profile->Sight &&
            UCTLockOnLibrary::IsEligibleTarget(Self,Target.Get(),true);
        if (TrackCounter)
        {
            LastSeen=Target->GetActorLocation();
            InvestigateUntil=Now+2;
            NextScan=0;
        }
        else if (Now>=NextScan) { Scan(Now); NextScan=Now+.2; }
        if (Policy) UpdateStrategy(Now);
        else if (Boss && ASC->GetNumericAttribute(UCTCombatAttributes::GetHealthAttribute())<=
            Profile->PhaseHealthRatio*ASC->GetNumericAttribute(UCTCombatAttributes::GetMaxHealthAttribute())) bPhaseTwo=true;
        if (!TrackCounter && Target.IsValid() && !UCTLockOnLibrary::IsEligibleTarget(Self,Target.Get())) Target.Reset();
        if (auto* C=Cast<ACharacter>(Self))
        {
            const bool Face=Target.IsValid() && !bReturning;
            C->GetCharacterMovement()->bOrientRotationToMovement=!Face;
            C->GetCharacterMovement()->bUseControllerDesiredRotation=Face;
        }
        if (Target.IsValid()) Brain->SetFocus(Target.Get());
        else Brain->ClearFocus(EAIFocusPriority::Gameplay);
        if (!Target.IsValid()) { Guard(false); Release(); return false; }
        const bool Swing=CTAI::Has(Target.Get(),StateAttacking);
        if (Swing && !bSawSwing)
        {
            ReactAt=Now+(Debug?ParryDelay:Profile->ReactionDelay);
            const auto Response=Policy && !Debug?Policy->ResolveReaction(GetDecisionSnapshot()):ECTBossTactic::Default;
            bReact=false;
            if (Response==ECTBossTactic::Guard) GuardUntil=Now+1;
            else if (Response==ECTBossTactic::Retreat) bRetreat=true;
            else
            {
                bReact=DebugMode==M::ParryOnly || Random.FRand()<Profile->ParryChance;
                if (!bReact && Random.FRand()<Profile->GuardChance) GuardUntil=Now+1;
            }
        }
        bSawSwing=Swing;
        if (!Swing) bReact=false;
        if (!Debug && Ally && !Leader) return false;
        auto* Eq=UCTEquipmentComponent::FindEquipment(Self);
        if (!Eq) return Report(TEXT("Missing equipment"));
        for (const auto& Spec:ASC->GetActivatableAbilities())
            if (Spec.IsActive() && Spec.Ability && Spec.Ability->GetAssetTags().HasTagExact(AbilityEquip))
                return Report(TEXT("Drawing weapon"));
        if (Eq->GetEquipState()!=ECTEquipState::Equipped)
        {
            if (Eq->GetEquipState()==ECTEquipState::Unequipped && Now>=NextRoll)
            {
                NextRoll=Now+.5;
                for (auto& Slot:Eq->Slots)
                    if (!Eq->GetWeaponInSlot(Slot.SlotTag).IsNone()) { Eq->RequestActivateSlot(Slot.SlotTag); break; }
            }
            return Report(TEXT("Waiting for weapon"));
        }
        return false;
    }
    const bool Valid=Target.IsValid();
    const float Range=Valid?Self->GetDistanceTo(Target.Get()):MAX_flt;
    const bool Near=Range<=Profile->Reach;
    const bool Facing=Valid && FVector::DotProduct(Self->GetActorForwardVector(),
        (Target->GetActorLocation()-Self->GetActorLocation()).GetSafeNormal2D())>.8;
    if (Valid && (Branch==B::Debug || Branch==B::Engage) && !Brain->LineOfSightTo(Target.Get()))
    {
        NextScan=0;
        return Report(TEXT("Lost sight"));
    }
    if (Branch==B::Debug)
    {
        if (!Debug) return false;
        if (!Valid) { Brain->StopMovement(); return Report(TEXT("No target")); }
        if (DebugMode==M::SingleAction && !bStep) { Guard(false); return Report(TEXT("Waiting for Step")); }
        if (DebugMode==M::BlockOnly) return Execute(A::Block);
        if (DebugMode==M::ParryOnly) return Execute((bStep || (Near && bReact && Now>=ReactAt))?A::Parry:A::Block);
        if (DebugMode==M::SingleAction && (Action==A::Block || Action==A::Dodge)) return Execute(Action);
        if (!Near)
        {
            Report(TEXT("Out of range"));
            if (bApproach) Move(Target->GetActorLocation(),Profile->Reach*.7);
            else Brain->StopMovement();
            return true;
        }
        if (!Facing) return Report(TEXT("Turning"));
        return Execute(DebugMode==M::AttackOnly && Action!=A::Heavy?A::Light:Action);
    }
    if (Branch==B::Return)
    {
        if (Ally && !Leader) { Brain->StopMovement(); return Report(TEXT("No leader")); }
        const FVector Anchor=Ally?Leader->GetActorLocation():Home;
        const float Distance=FVector::Dist2D(Self->GetActorLocation(),Anchor);
        bReturning=Distance>(bReturning?200.f:Profile->Leash);
        if (!bReturning) return false;
        Guard(false);
        Release();
        Brain->ClearFocus(EAIFocusPriority::Gameplay);
        Report(TEXT("Return"));
        Move(Anchor,140);
        return true;
    }
    if (Branch==B::Search)
    {
        if (Ally && Leader)
        {
            Report(TEXT("Follow"));
            Move(Leader->GetActorLocation()-Leader->GetActorForwardVector()*160+Leader->GetActorRightVector()*120,90);
        }
        else
        {
            Report(Now<InvestigateUntil?TEXT("Investigate"):TEXT("Idle"));
            Move(Now<InvestigateUntil?LastSeen:Home,90);
        }
        return true;
    }
    if (!Valid) return false;
    if (!Debug && Target->IsPlayerControlled() && CTAI::Has(Target.Get(),Counter))
    {
        Guard(false);
        bReact=bSawSwing=bRetreat=false;
        GuardUntil=0;
        Report(TEXT("Circling during counter"));
        Circle();
        return true;
    }
    if (Branch==B::Reaction)
    {
        // The stagger window takes priority over recovery, guard and normal attacks.
        if (!Debug && CTAI::CanFinish(Self,Target.Get()) && Brain->LineOfSightTo(Target.Get()))
        {
            Guard(false);
            auto* Pool=GetWorld()->GetSubsystem<UCTCombatEncounterSubsystem>();
            if (Profile->bUseTokens && !Pool->HasCapacity(this,Target.Get()))
            {
                Circle();
                return Report(TEXT("Waiting to execute"));
            }
            if (Pool->Positions.Remove(this)) NextMove=0;
            if (Range>UCTAbilitySystemComponent::ExecutionRange)
            {
                Move(Target->GetActorLocation(),UCTAbilitySystemComponent::ExecutionRange*.65f);
                return Report(TEXT("Approach for execution"));
            }
            Brain->StopMovement();
            if (Profile->bUseTokens) Lease=Pool->Acquire(this,Target.Get());
            if (Profile->bUseTokens && !Lease)
                return Report(TEXT("Waiting to execute"));
            if (ASC->TryExecuteAI(Target.Get()))
            {
                Committed=Target;
                ++RequestId;
                return Report(TEXT("Executing"));
            }
            Release();
            return Report(TEXT("Execution blocked"));
        }
        if (!Near || !Facing) return false;
        if ((Boss || Policy) && Blocks>=Profile->BlocksToCounter && Now<BlockExpiry && Now>=Ready)
        {
            if (!Policy) return Execute(A::Light);
            if (PickPattern(true)) return true;
        }
        if (bReact && Now>=Ready) return Execute(Now>=ReactAt?A::Parry:A::Block);
        if (Now<GuardUntil) return Execute(A::Block);
        if (bRetreat && Now>=Ready) { bRetreat=false; return Execute(A::Dodge); }
        if (Policy && Tactic==ECTBossTactic::Guard) return Execute(A::Block);
        return false;
    }
    Guard(false);
    if (Now<Ready) { Report(TEXT("Reposition")); Circle(); return true; }
    auto* Pool=GetWorld()->GetSubsystem<UCTCombatEncounterSubsystem>();
    // Check capacity before pursuit without reserving a token outside attack range.
    if (Profile->bUseTokens && Range<=Profile->Reach+300 && !Pool->HasCapacity(this,Target.Get()))
    {
        Report(TEXT("Waiting for token"));
        Circle();
        return true;
    }
    if (Pool->Positions.Remove(this)) NextMove=0;
    if (!Near)
    {
        Report(TEXT("Approach"));
        Move(Target->GetActorLocation(),Profile->Reach*.75f);
        return true;
    }
    if (!Facing) { Brain->StopMovement(); return Report(TEXT("Turning")); }
    if (Now>=NextRoll)
    {
        NextRoll=Now+2;
        if (Random.FRand()<Profile->DodgeChance) return Execute(A::Dodge);
    }
    if (Policy)
    {
        if (PickPattern(false)) return true;
        Ready=Now+.2;
        Circle();
        return Report(TEXT("No eligible pattern"));
    }
    return Execute(Random.FRand()<Profile->HeavyChance+(bPhaseTwo?.25:0.)?A::Heavy:A::Light);
}
