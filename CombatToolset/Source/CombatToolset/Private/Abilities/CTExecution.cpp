#include "Abilities/CTAbilitySystemComponent.h"
#include "CTAssetPaths.h"
#include "Abilities/CTCombatAttributes.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Blueprint/UserWidget.h"
#include "Components/WidgetComponent.h"
#include "Components/CapsuleComponent.h"
#include "CTGameplayTags.h"
#include "Defense/CTDefenseLibrary.h"
#include "Defense/CTDefenseActions.h"
#include "Animation/CTCombatAnimSet.h"
#include "Animation/AnimMontage.h"
#include "Core/CameraShakeAsset.h"
#include "Core/CameraRigAsset.h"
#include "Sound/SoundBase.h"
#include "GameplayEffect.h"
#include "UObject/StrongObjectPtr.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "Hitbox/CTHitLibrary.h"
#include "LockOn/CTLockOnComponent.h"
#include "Kismet/GameplayStatics.h"

namespace CTExecution
{


    void Sound(AActor* Actor, USoundBase* Clip, float Volume)
    {
        if (Clip && Volume > 0.f && IsValid(Actor) && Actor->GetNetMode() != NM_DedicatedServer)
            UGameplayStatics::PlaySoundAtLocation(Actor, Clip, Actor->GetActorLocation(), Volume);
    }

    bool Alive(const UCTAbilitySystemComponent* ASC)
    {
        return ASC && !ASC->HasMatchingGameplayTag(CTGameplayTags::Dead) &&
            ASC->HasAttributeSetForAttribute(UCTCombatAttributes::GetHealthAttribute()) &&
            ASC->GetNumericAttribute(UCTCombatAttributes::GetHealthAttribute()) > 0.f;
    }
}

// The timed stagger effect owns the window even when a hit interrupts its animation.
void UCTAbilitySystemComponent::OnStaggerChanged(FGameplayTag Tag, int32 Count)
{
    RefreshFinishTip(Tag, Count);
    if (Count > 0)
    {
        if (!bExecuting && CTExecution::Alive(this)) StaggerControl.Acquire(GetAvatarActor());
        return;
    }
    StaggerControl.Release();
    if (ResumedLoop.IsValid() && GetCurrentMontage() == ResumedLoop.Get()) CurrentMontageStop(.12f);
    ResumedLoop.Reset();
    if (IsOwnerActorAuthoritative() && !bExecuting && CTExecution::Alive(this))
        CTDefenseLibrary::RestoreBrokenPosture(*this);
}

void UCTAbilitySystemComponent::ResumeStaggerLoop()
{
    if (!IsOwnerActorAuthoritative() || bExecuting || !CTExecution::Alive(this) ||
        !HasMatchingGameplayTag(CTGameplayTags::Staggered)) return;
    const auto Tag = FGameplayTag::RequestGameplayTag(TEXT("Animation.Stagger.Loop"));
    if (auto* Loop = UCTCombatAnimSet::ForActor<UAnimMontage>(GetAvatarActor(), Tag))
    {
        if (PlayMontage(nullptr, FGameplayAbilityActivationInfo(), Loop, 1.f) > 0.f)
        {
            ResumedLoop = Loop;
            if (auto* Anim = AbilityActorInfo->GetAnimInstance())
                if (auto* Instance = Anim->GetActiveInstanceForMontage(Loop)) Instance->PushDisableRootMotion();
        }
    }
}

void UCTAbilitySystemComponent::RefreshFinishTip(FGameplayTag, int32 Count)
{
    auto* Avatar = Cast<ACharacter>(GetAvatarActor());
    if (Count <= 0 || !Avatar || bExecuting || GetNetMode() == NM_DedicatedServer ||
        !UCTHitLibrary::IsHostile(UGameplayStatics::GetPlayerPawn(this, 0), Avatar))
    {
        if (FinishTip.IsValid()) FinishTip->DestroyComponent();
        FinishTip.Reset();
        return;
    }
    if (FinishTip.IsValid() || HasMatchingGameplayTag(CTGameplayTags::Dead)) return;
    auto* Class = LoadClass<UUserWidget>(nullptr, *CTAssetPaths::Resolve(TEXT("UI/WBP_FinishTip.WBP_FinishTip_C")));
    if (!Class) return;
    auto* Tip = NewObject<UWidgetComponent>(Avatar);
    Tip->SetupAttachment(Avatar->GetRootComponent());
    Tip->SetRelativeLocation(FVector(0, 0, 40));
    Tip->SetWidgetSpace(EWidgetSpace::Screen);
    Tip->SetDrawSize(FVector2D(96, 96));
    Tip->SetWidgetClass(Class);
    Tip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Tip->RegisterComponent();
    FinishTip = Tip;
}

bool UCTAbilitySystemComponent::IsExecutionCandidate(const AActor* Attacker) const
{
    using namespace CTGameplayTags;
    return !bExecuting && HasMatchingGameplayTag(Staggered) && !HasMatchingGameplayTag(Counter) &&
        CTExecution::Alive(this) && GetNumericAttribute(UCTCombatAttributes::GetPostureAttribute()) <= 0.f &&
        UCTHitLibrary::IsHostile(Attacker, GetAvatarActor());
}

UCTAbilitySystemComponent* UCTAbilitySystemComponent::FindExecutionTarget(AActor* Required) const
{
    using namespace CTGameplayTags;
    const auto* Player = Cast<ACharacter>(GetAvatarActor());
    if (!Player || (!Required && !Player->IsPlayerControlled()) || !CTExecution::Alive(this) || bExecuting ||
        HasMatchingGameplayTag(Counter) || HasMatchingGameplayTag(Staggered) ||
        HasMatchingGameplayTag(HitReactLocked) || HasMatchingGameplayTag(DodgeLocked)) return nullptr;
    UCTAbilitySystemComponent* Best = nullptr;
    double Limit = FMath::Square(ExecutionRange);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(CTExecutionSight), false, Player);
    for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
    {
        auto* Candidate = *It;
        if (Required && Candidate != Required) continue;
        const double Distance = Player->GetSquaredDistanceTo(Candidate);
        if (Distance > Limit || Candidate == Player) continue;
        auto* Target = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Candidate));
        if (!Target || !Target->IsExecutionCandidate(Player)) continue;
        FHitResult Hit;
        if (GetWorld()->LineTraceSingleByChannel(Hit, Player->GetActorLocation(), Candidate->GetActorLocation(),
            ECC_Visibility, Query) && Hit.GetActor() != Candidate) continue;
        Best = Target;
        Limit = Distance;
    }
    return Best;
}

void UCTAbilitySystemComponent::ServerExecute_Implementation(AActor* Victim)
{
    StartExecution(Victim, FindExecutionTarget());
}

bool UCTAbilitySystemComponent::TryExecuteAI(AActor* Victim)
{
    auto* Pawn = Cast<APawn>(GetAvatarActor());
    if (!IsOwnerActorAuthoritative() || !Pawn || Pawn->IsPlayerControlled() || !IsValid(Victim) || bExecuting) return false;
    StartExecution(Victim, FindExecutionTarget(Victim));
    return bExecuting;
}

void UCTAbilitySystemComponent::StartExecution(AActor* Victim, UCTAbilitySystemComponent* Target)
{
    auto* Player = Cast<ACharacter>(GetAvatarActor());
    auto* Enemy = Cast<ACharacter>(Victim);
    const auto* Definition = Execution.GetRow<FCTExecutionRow>(TEXT("Execute"));
    if (!Definition || !Definition->AttackerAnimation || !Definition->VictimAnimation || !Definition->DamageEffect ||
        Definition->ImpactTime < 0.f || Definition->ImpactTime >= FMath::Min(Definition->AttackerAnimation->GetPlayLength(),
            Definition->VictimAnimation->GetPlayLength())) return;
    if (!Enemy || !Player || !Target || Target->GetAvatarActor() != Enemy ||
        !AbilityActorInfo.IsValid() || !Target->AbilityActorInfo.IsValid() ||
        !AbilityActorInfo->GetAnimInstance() || !Target->AbilityActorInfo->GetAnimInstance()) return;
    FCTParryTargetData Data;
    Data.DefenderLocation = Player->GetActorLocation();
    Data.DefenderYaw = (Enemy->GetActorLocation() - Player->GetActorLocation()).Rotation().Yaw;
    FCTParryCounterRow Row;
    Row.AlignDistance = Definition->AlignDistance;
    Row.AlignYawOffset = Definition->AlignYawOffset;
    const auto Goal = CTDefenseLibrary::FindAlignment(*Enemy, *Player, Data, Row);
    if (!Goal) return;
    const auto* Attack = Definition->AttackerAnimation.Get();
    const auto* Fall = Definition->VictimAnimation.Get();
    if (AbilityActorInfo->GetAnimInstance()->GetSkelMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton() != Attack->GetSkeleton() ||
        Target->AbilityActorInfo->GetAnimInstance()->GetSkelMeshComponent()->GetSkeletalMeshAsset()->GetSkeleton() != Fall->GetSkeleton()) return;
    FGameplayTagContainer Combat(CTGameplayTags::AbilityRoot);
    CancelAbilities(&Combat);
    Target->CancelAbilities(&Combat);
    MulticastExecute(Enemy, Goal->GetLocation(), Data.DefenderYaw, const_cast<UDataTable*>(Execution.DataTable.Get()), Execution.RowName);
}

void UCTAbilitySystemComponent::MulticastExecute_Implementation(ACharacter* Victim, FVector_NetQuantize100 Goal, float Yaw, UDataTable* Table, FName RowName)
{
    auto* Player = Cast<ACharacter>(GetAvatarActor());
    auto* Target = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Victim));
    const auto* Definition = Table ? Table->FindRow<FCTExecutionRow>(RowName, TEXT("Execution")) : nullptr;
    if (!Player || !Victim || !Target || !Definition) return;
    ActiveExecution = *Definition;
    Target->ExecutionVictimLock = Victim->FindComponentByClass<UCTLockOnComponent>();
    if (auto* Lock = Target->ExecutionVictimLock.Get()) Lock->SetCounterVictim(true);
    for (auto* Side : {this, Target})
    {
        auto* Avatar = Side == Target ? Victim : Player;
        Side->StaggerControl.Release();
        Side->bExecuting = true;
        Side->RefreshFinishTip({}, 0);
        Side->ExecutionPeer = Side == Target ? Player : Victim;
        Side->ExecutionControl.Acquire(Avatar);
        for (auto Tag : {CTGameplayTags::Counter.GetTag(), CTGameplayTags::HitReactLocked.GetTag(),
            CTGameplayTags::Invulnerable.GetTag(), CTGameplayTags::Untargetable.GetTag()})
            Side->AddLooseGameplayTag(Tag);
    }

    // Both participants use the same time and mark, including simulated proxies.
    const auto Start = Victim->GetActorTransform();
    const auto Facing = Player->GetActorQuat();
    const double At = GetWorld()->GetTimeSeconds();
    const TWeakObjectPtr<UCTAbilitySystemComponent> WeakTarget(Target);
    auto Align = FTimerDelegate::CreateUObject(this, &ThisClass::UpdateExecutionAlignment,
        WeakTarget, At, Start, FVector(Goal), Facing, Yaw);
    FTimerManagerTimerParameters Params;
    Params.bLoop = true;
    Params.bMaxOncePerFrame = true;
    GetWorld()->GetTimerManager().SetTimer(AlignmentTimer, Align, .005f, Params);
}

void UCTAbilitySystemComponent::UpdateExecutionAlignment(TWeakObjectPtr<UCTAbilitySystemComponent> WeakTarget,
    double At, FTransform Start, FVector Goal, FQuat Facing, float Yaw)
{
    auto* Other = WeakTarget.Get();
    auto* A = Cast<ACharacter>(GetAvatarActor());
    auto* B = ExecutionPeer.Get();
    if (!bExecuting || !IsValid(A) || !B || !Other || !Other->bExecuting ||
        Other->GetAvatarActor() != B || Other->ExecutionPeer.Get() != A)
    {
        ReleaseExecution();
        if (Other && Other->bExecuting && Other->ExecutionPeer.Get() == A)
        {
            Other->ReleaseExecution();
            Other->OnStaggerChanged(CTGameplayTags::Staggered, Other->GetTagCount(CTGameplayTags::Staggered));
        }
        return;
    }
    const double T = FMath::Clamp((GetWorld()->GetTimeSeconds() - At) / FMath::Max(.001f, ActiveExecution.AlignDuration), 0., 1.);
    const double Alpha = FMath::SmoothStep(0., 1., T);
    A->SetActorRotation(FQuat::Slerp(Facing, FRotator(0,Yaw,0).Quaternion(), Alpha));
    B->SetActorLocationAndRotation(FMath::Lerp(Start.GetLocation(), Goal, Alpha),
        FQuat::Slerp(Start.GetRotation(), FRotator(0,Yaw+180.f+ActiveExecution.AlignYawOffset,0).Quaternion(), Alpha),
        false, nullptr, ETeleportType::TeleportPhysics);
    if (T >= 1. && bExecuting)
    {
        GetWorld()->GetTimerManager().ClearTimer(AlignmentTimer);
        PlayExecution(ExecutionPeer.Get());
    }
}
void UCTAbilitySystemComponent::PlayExecution(ACharacter* Victim)
{
    auto* Player = Cast<ACharacter>(GetAvatarActor());
    auto* Target = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Victim));
    auto* Attack = ActiveExecution.AttackerAnimation.Get();
    auto* Fall = ActiveExecution.VictimAnimation.Get();
    if (!Player || !Target || !Attack || !Fall)
    {
        ReleaseExecution();
        if (Target) Target->ReleaseExecution();
        return;
    }
    const float Duration = FMath::Max(Attack->GetPlayLength(), Fall->GetPlayLength());
    auto& Timers = GetWorld()->GetTimerManager();
    for (auto* Side : {this, Target})
    {
        const bool bVictim = Side == Target;
        auto* Anim = Side->AbilityActorInfo.IsValid() ? Side->AbilityActorInfo->GetAnimInstance() : nullptr;
        auto* Montage = UAnimMontage::CreateSlotAnimationAsDynamicMontage(bVictim ? Fall : Attack, TEXT("FullBody"), .08f, .05f);
        // Hold the final victim pose at full weight until a survivor starts getting up.
        if (Montage && bVictim) Montage->bEnableAutoBlendOut = false;
        if (Anim && Montage) Anim->Montage_Play(Montage);
        if (auto* Playback = Anim && Montage ? Anim->GetActiveInstanceForMontage(Montage) : nullptr)
            Playback->PushDisableRootMotion();
        else if (IsOwnerActorAuthoritative())
        {
            ReleaseExecution();
            Target->ReleaseExecution();
            Target->OnStaggerChanged(CTGameplayTags::Staggered, Target->GetTagCount(CTGameplayTags::Staggered));
            Target->ResumeStaggerLoop();
            return;
        }
    }

    CTExecution::Sound(Player, ActiveExecution.StartSound, ActiveExecution.SoundVolume);
    Timers.SetTimer(SwingTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
    {
        CTExecution::Sound(GetAvatarActor(), ActiveExecution.SwingSound, ActiveExecution.SoundVolume);
    }), FMath::Max(.001f, ActiveExecution.SwingTime), false);
    Timers.SetTimer(FallTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
    {
        CTExecution::Sound(ExecutionPeer.Get(), ActiveExecution.FallSound, ActiveExecution.SoundVolume);
    }), FMath::Max(.001f, ActiveExecution.FallTime), false);
    Timers.SetTimer(ImpactTimer, this, &ThisClass::ExecutionImpact, FMath::Max(.001f, ActiveExecution.ImpactTime), false);
    Timers.SetTimer(ExecutionTimer, this, &ThisClass::ReleaseExecution, Duration, false);
    Target->ActiveExecution = ActiveExecution;
    Timers.SetTimer(Target->ExecutionTimer, Target, &ThisClass::FinishExecutionVictim, Duration, false);

    if (auto* PC = Cast<APlayerController>(Player->GetController()); PC && PC->IsLocalController())
    {
        ExecutionShot = MakeShared<FCTPairShot>();
        ExecutionShot->Start(Player, Victim, ActiveExecution.CameraRig);
        Timers.SetTimer(ShotTimer, this, &ThisClass::StopExecutionCamera,
            FMath::Max(.01f, Duration - ActiveExecution.CameraExitLead), false);
    }
}

void UCTAbilitySystemComponent::FinishExecutionVictim()
{
    // Clearing an executing timer destroys its delegate immediately. Do not read
    // captured data after release, or rely on ActiveExecution retaining the montage.
    ExecutionTimer.Invalidate();
    if (!bExecuting) return;
    const TWeakObjectPtr<AActor> Avatar(GetAvatarActor());
    const TStrongObjectPtr<UAnimMontage> Recovery(ActiveExecution.GetUpMontage.Get());
    ReleaseExecution();
    const auto CanRecover = [this, Avatar]()
    {
        return IsValid(this) && IsRegistered() && Avatar.IsValid() && GetAvatarActor() == Avatar.Get() &&
            !bExecuting && IsOwnerActorAuthoritative() && CTExecution::Alive(this);
    };
    if (!CanRecover()) return;
    CTDefenseLibrary::RestoreBrokenPosture(*this);
    if (!CanRecover() || !AbilityActorInfo.IsValid()) return;
    auto* Anim = AbilityActorInfo->GetAnimInstance();
    if (!IsValid(Anim)) return;
    if (!Recovery.IsValid() || PlayMontage(nullptr, FGameplayAbilityActivationInfo(), Recovery.Get(), 1.f) <= 0.f)
        Anim->Montage_Stop(.25f);
}

void UCTAbilitySystemComponent::ApplyPairedImpact(UAbilitySystemComponent& Source,
    TSubclassOf<UGameplayEffect> Effect, float HealthDamage, float PostureDamage)
{
    if (!IsOwnerActorAuthoritative() || !Effect || PairedImpactSpec) return;
    const auto Spec = Source.MakeOutgoingSpec(Effect, 1.f, Source.MakeEffectContext());
    if (!Spec.IsValid()) return;
    Spec.Data->SetSetByCallerMagnitude(CTGameplayTags::HealthDamage, -FMath::Max(0.f, HealthDamage));
    Spec.Data->SetSetByCallerMagnitude(CTGameplayTags::PostureDamage, -FMath::Max(0.f, PostureDamage));
    TGuardValue<const FGameplayEffectSpec*> Impact(PairedImpactSpec, Spec.Data.Get());
    ApplyGameplayEffectSpecToSelf(*Spec.Data);
}

void UCTAbilitySystemComponent::ExecutionImpact()
{
    auto* Victim = ExecutionPeer.Get();
    auto* Target = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Victim));
    if (!Victim || !Target || !Target->bExecuting || Target->ExecutionPeer.Get() != GetAvatarActor()) return;
    CTExecution::Sound(Victim, ActiveExecution.ImpactSound, ActiveExecution.SoundVolume);
    UCTCounterCameraModifier::PlayImpact(GetAvatarActor(), ActiveExecution.ImpactCameraShake, ActiveExecution.ImpactShakeScale);

    if (!IsOwnerActorAuthoritative() || !CTExecution::Alive(Target)) return;
    // Capture the contact before a lethal effect can change the victim pose.
    const auto Health = UCTCombatAttributes::GetHealthAttribute();
    const float Before = Target->GetNumericAttribute(Health);
    const auto Cue = CTDefenseLibrary::MakeHeavyHitCue(GetAvatarActor(), *Victim);
    Target->ApplyPairedImpact(*this, ActiveExecution.DamageEffect, ActiveExecution.HealthDamage);
    if (IsValid(Victim) && IsValid(Target) && Target->GetNumericAttribute(Health) < Before)
    {
        MulticastHitCue(Victim, CTGameplayTags::CueExecution, Cue, nullptr);
    }
}

void UCTAbilitySystemComponent::StopExecutionCamera()
{
    if (ExecutionShot) ExecutionShot->Stop();
    ExecutionShot.Reset();
}

void UCTAbilitySystemComponent::ReleaseExecution()
{
    if (!bExecuting) return;
    bExecuting = false;
    if (GetWorld())
    {
        auto& Timers = GetWorld()->GetTimerManager();
        Timers.ClearTimer(ExecutionTimer);
        Timers.ClearTimer(AlignmentTimer);
        Timers.ClearTimer(ShotTimer);
        Timers.ClearTimer(ImpactTimer);
        Timers.ClearTimer(SwingTimer);
        Timers.ClearTimer(FallTimer);
    }
    StopExecutionCamera();
    if (auto* Lock = ExecutionVictimLock.Get()) Lock->SetCounterVictim(false);
    ExecutionVictimLock.Reset();
    ExecutionControl.Release();
    ExecutionPeer.Reset();
    ActiveExecution = {};
    for (auto Tag : {CTGameplayTags::Counter.GetTag(), CTGameplayTags::HitReactLocked.GetTag(),
        CTGameplayTags::Invulnerable.GetTag(), CTGameplayTags::Untargetable.GetTag()})
        RemoveLooseGameplayTag(Tag);
}
