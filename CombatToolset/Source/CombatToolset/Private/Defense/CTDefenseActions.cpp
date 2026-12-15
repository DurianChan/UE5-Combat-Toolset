#include "Defense/CTDefenseActions.h"
#include "CTAssetPaths.h"
#include "Combo/CTComboTypes.h"
#include "Animation/CTCombatAnimSet.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/CTCombatAttributes.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/PlayerCameraManager.h"
#include "Core/CameraEvaluationContext.h"
#include "Core/CameraRigAsset.h"
#include "Core/CameraSystemEvaluator.h"
#include "GameFramework/GameplayCameraComponentBase.h"
#include "GameFramework/IGameplayCameraSystemHost.h"
#include "CTGameplayTags.h"
#include "Defense/CTDefenseLibrary.h"
#include "Defense/CTGA_Defense.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Hitbox/CTHitLibrary.h"
#include "AIController.h"
#include "LockOn/CTLockOnComponent.h"

void FCTCounterControlLock::Acquire(AActor* Avatar)
{
    auto* Owner = Cast<ACharacter>(Avatar);
    if (!Owner || Character.IsValid()) return;
    Character = Owner;
    SuspendedLockOn = Owner->FindComponentByClass<UCTLockOnComponent>();
    if (auto* Lock = SuspendedLockOn.Get()) ++Lock->ControlLockDepth;
    auto* Movement = Owner->GetCharacterMovement();
    bControllerYaw = Owner->bUseControllerRotationYaw;
    bOrientToMovement = Movement->bOrientRotationToMovement;
    bControllerDesired = Movement->bUseControllerDesiredRotation;
    Owner->bUseControllerRotationYaw = false;
    Movement->bOrientRotationToMovement = false;
    Movement->bUseControllerDesiredRotation = false;
    if (auto* PC = Cast<APlayerController>(Owner->GetController()); PC && PC->IsLocalController())
    {
        InputOwner = PC;
        PC->SetIgnoreMoveInput(true);
    }
    if (auto* AI = Cast<AAIController>(Owner->GetController()))
    {
        AI->StopMovement();
        AI->ClearFocus(EAIFocusPriority::Gameplay);
    }
    Owner->ConsumeMovementInputVector();
    Movement->StopMovementImmediately();
}

void FCTCounterControlLock::Release()
{
    // Only balance our own input lock, even if possession changed during the montage.
    if (auto* PC = InputOwner.Get()) PC->SetIgnoreMoveInput(false);
    InputOwner.Reset();
    if (auto* Owner = Character.Get())
    {
        Owner->bUseControllerRotationYaw = bControllerYaw;
        auto* Movement = Owner->GetCharacterMovement();
        Movement->bOrientRotationToMovement = bOrientToMovement;
        Movement->bUseControllerDesiredRotation = bControllerDesired;
    }
    Character.Reset();
    // Restore the saved rotation flags first, then resolve the current target
    // and guard state. The original target may have died during the montage.
    if (auto* Lock = SuspendedLockOn.Get())
    {
        if (--Lock->ControlLockDepth == 0 && !Lock->bEndingPlay && IsValid(Lock->GetOwner()))
        {
            Lock->UpdateStrafe();
        }
    }
    SuspendedLockOn.Reset();
}

void UCTAction_PlayDefense::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    using namespace CTGameplayTags;
    const auto* Info = Context.GetActorInfo();
    auto& Ability = *CastChecked<UCTGA_Defense>(Context.Ability);
    Ability.ActiveAction = this;
    const auto Resolve = [&](FGameplayTag Tag)
    {
        return UCTCombatAnimSet::ForActor<UAnimMontage>(Context.Avatar, Tag);
    };
    UAnimMontage* Selected = Resolve(AnimationTag);
    if (Phase <= ECTDefensePhase::BlockPerfect)
    {
        AddTagsScoped(FGameplayTagContainer(Blocking));
    }
    if (Phase == ECTDefensePhase::BlockBroken)
    {
        AddTagsScoped(FGameplayTagContainer(BlockBroken));
        if (auto* ASC = Cast<UCTAbilitySystemComponent>(Context.ASC))
        {
            ASC->SetGuardBrokenUntil(GetWorld()->GetTimeSeconds() + 1.0);
        }
    }
    if (Phase == ECTDefensePhase::BlockExit && Info && Info->IsNetAuthority())
    {
        CTDefenseLibrary::ApplyDefenseEffect(Context.Avatar, *Context.ASC, TEXT("GE_PostureRegenDelay"));
    }
    if (Phase == ECTDefensePhase::StaggerEnd)
    {
        AddTagsScoped(FGameplayTagContainer(StaggerRecovering));
    }
    if (Phase == ECTDefensePhase::BlockHit && Context.Event.bHasGameplayEvent &&
        Context.Event.GameplayEvent.EventMagnitude > 0.f && !AlternativeTags.IsEmpty())
    {
        Selected = Resolve(AlternativeTags[0]);
    }
    if ((Phase == ECTDefensePhase::Parry || Phase == ECTDefensePhase::BlockPerfect) && !AlternativeTags.IsEmpty())
    {
        const uint32 Key = static_cast<uint32>(Ability.GetCurrentActivationInfo().GetActivationPredictionKey().Current);
        Selected = Resolve(AlternativeTags[Key % AlternativeTags.Num()]);
    }
    if (Phase == ECTDefensePhase::Counter)
    {
        const auto* Data = Context.Event.bHasGameplayEvent ? Context.Event.GameplayEvent.TargetData.Get(0) : nullptr;
        const auto* CounterData = Data && Data->GetScriptStruct() == FCTParryTargetData::StaticStruct() ? static_cast<const FCTParryTargetData*>(Data) : nullptr;
        const FCTParryCounterRow* Row = CounterData ? CTDefenseLibrary::FindCounter(CounterData->CounterRow) : nullptr;
        Selected = Row ? Resolve(Row->AttackerTag) : nullptr;
        if (Selected)
        {
            AddTagsScoped(FGameplayTagContainer(Counter));
            AddTagsScoped(FGameplayTagContainer(Invulnerable));
            AddTagsScoped(FGameplayTagContainer(Untargetable));
            AddTagsScoped(FGameplayTagContainer(HitReactLocked));
        }
    }
    if (auto* Reaction = Cast<UCTGA_ParriedReaction>(&Ability))
    {
        const auto* Row = Reaction->GetCounterRow();
        if (Phase == ECTDefensePhase::AlignVictim)
        {
            const AActor* Defender = Reaction->GetDefender();
            const auto Goal = Defender && Row ? CTDefenseLibrary::FindAlignment(*Context.Avatar, *Defender, Reaction->GetAlignmentData(), *Row) : TOptional<FTransform>();
            Reaction->bAlignmentFailed = !Goal.IsSet();
            if (!Goal)
            {
                if (Info && Info->IsNetAuthority())
                {
                    if (auto* DefenderASC = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Defender)))
                    {
                        DefenderASC->ClientAbortCounter();
                    }
                }
                FinishAction();
                return;
            }
            if (ACharacter* Character = Cast<ACharacter>(Context.Avatar))
            {
                Character->GetCharacterMovement()->StopMovementImmediately();
            }
            StartAlignment = Context.Avatar->GetActorTransform();
            GoalAlignment = Goal.GetValue();
            AlignmentTime = 0.f;
            return;
        }
        if (Phase == ECTDefensePhase::Victim)
        {
            if (Reaction->bAlignmentFailed)
            {
                Reaction->ApplyCounterDamage();
            }
            else
            {
                Selected = Row ? Resolve(Row->VictimTag) : nullptr;
            }
        }
        if (Phase == ECTDefensePhase::GetUp)
        {
            // A missing impact notify must not postpone a lethal result until after GetUp.
            Reaction->ApplyCounterDamage();
            const bool bAlive = !Context.ASC->HasMatchingGameplayTag(Dead) &&
                Context.ASC->GetNumericAttribute(UCTCombatAttributes::GetHealthAttribute()) > 0.f;
            Selected = Row && bAlive && Row->bVictimEndsDown && !Reaction->bAlignmentFailed ? Resolve(Row->GetUpTag) : nullptr;
        }
    }
    if (!Selected)
    {
        FinishAction(Phase == ECTDefensePhase::GetUp || Phase == ECTDefensePhase::StaggerEnd ? EGAEResult::Succeeded : EGAEResult::Failed);
        return;
    }
    if (Phase == ECTDefensePhase::Victim)
    {
        // Existing GA assets were authored with Completed. Hand off while the down pose still has weight.
        Completion = EGAEMontageCompletion::BlendOut;
        bAllowInterruptAfterBlendOut = false;
    }
    if (Phase == ECTDefensePhase::Counter)
    {
        // The counter montage blends at its last frame so guard can resume underneath.
        CounterControl.Acquire(Context.Avatar);
    }
    TGuardValue<TObjectPtr<UAnimMontage>> MontageGuard(Montage, Selected);
    Super::OnEnter_Implementation(Context);
    const auto* Anim = Info ? Info->GetAnimInstance() : nullptr;
    auto* Playback = Anim ? Anim->GetActiveInstanceForMontage(Selected) : nullptr;
    if (IsEntered() && Playback)
    {
        PlaybackId = Playback->GetInstanceID();
        PlayingMontage = Selected;
        if (Phase == ECTDefensePhase::Counter || Phase == ECTDefensePhase::Victim ||
            Phase == ECTDefensePhase::StaggerStart || Phase == ECTDefensePhase::StaggerLoop)
        {
            // The alignment already established a shared mark. Do not integrate two independent
            // root trajectories over it. The suppression belongs to this playback instance only.
            Playback->PushDisableRootMotion();
            if (auto* Character = Cast<ACharacter>(Context.Avatar))
                Character->GetCharacterMovement()->StopMovementImmediately();
        }
        if (Phase == ECTDefensePhase::Counter)
        {
            StartCamera(Context);
        }
    }
}

void UCTAction_PlayDefense::OnTick_Implementation(const FGAEExecutionContext& Context, float DeltaSeconds)
{
    if (Phase == ECTDefensePhase::AlignVictim)
    {
        AlignmentTime += DeltaSeconds;
        const float Alpha = FMath::Clamp(AlignmentTime / .1f, 0.f, 1.f);
        const float Eased = FMath::SmoothStep(0.f, 1.f, Alpha);
        const FVector Position = FMath::Lerp(StartAlignment.GetLocation(), GoalAlignment.GetLocation(), Eased);
        const FQuat Rotation = FQuat::Slerp(StartAlignment.GetRotation(), GoalAlignment.GetRotation(), Eased);
        Context.Avatar->SetActorLocationAndRotation(Position, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
        if (Alpha >= 1.f)
        {
            FinishAction();
        }
    }
    else if (Phase == ECTDefensePhase::StaggerLoop &&
        GetWorld()->GetTimeSeconds() >= CastChecked<UCTGA_Stagger>(Context.Ability)->StaggerEndsAt)
    {
        FinishAction();
    }
}

bool UCTAction_PlayDefense::IsParryWindowOpen() const
{
    if (Phase != ECTDefensePhase::Parry || !IsEntered() || WindowCount <= 0 || !PlayingMontage) return false;
    const auto* Ability = GetAbility();
    const auto* Info = Ability ? Ability->GetCurrentActorInfo() : nullptr;
    const auto* Anim = Info ? Info->GetAnimInstance() : nullptr;
    const auto* Instance = Anim ? Anim->GetActiveInstanceForMontage(PlayingMontage) : nullptr;
    return Instance && Instance->GetInstanceID() == PlaybackId && Instance->IsPlaying();
}

void UCTAction_PlayDefense::UpdateWindow(const UAnimSequenceBase* Animation, int32 Playback, ECTDefenseWindow Window, bool bBegin)
{
    const auto* Block = Cast<UCTGA_Block>(GetAbility());
    if (!IsEntered() || PlayingMontage != Animation || PlaybackId != Playback ||
        (Window == ECTDefenseWindow::PerfectBlock && (Phase != ECTDefensePhase::BlockEnter || !Block || !Block->bAllowPerfectBlock)) ||
        (Window == ECTDefenseWindow::Parry && Phase != ECTDefensePhase::Parry))
    {
        return;
    }
    if (CTCombo::IsTimingDebugEnabled())
        UE_LOG(LogTemp, Display, TEXT("CTTiming %s %s %s"), *GetNameSafe(Animation),
            *UEnum::GetValueAsString(Window), bBegin ? TEXT("open") : TEXT("close"));
    const int32 Before = WindowCount;
    WindowCount = FMath::Max(0, WindowCount + (bBegin ? 1 : -1));
    const FGameplayTag Tag = Window == ECTDefenseWindow::Parry ? CTGameplayTags::ParryWindow : CTGameplayTags::PerfectBlockWindow;
    if (!Before && WindowCount)
    {
        AddTagsScoped(FGameplayTagContainer(Tag));
    }
    else if (Before && !WindowCount)
    {
        RemoveTagScoped(Tag);
    }
}

void UCTAction_PlayDefense::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    CastChecked<UCTGA_Defense>(Context.Ability)->ActiveAction.Reset();
    PlaybackId = INDEX_NONE;
    WindowCount = 0;
    GetWorld()->GetTimerManager().ClearTimer(CameraTimer);
    StopCamera();
    CounterControl.Release();
    TGuardValue<TObjectPtr<UAnimMontage>> MontageGuard(Montage, PlayingMontage);
    Super::OnExit_Implementation(Context, Reason);
    PlayingMontage = nullptr;
}

void UCTAction_PlayDefense::StartCamera(const FGAEExecutionContext& Context)
{
    const auto* CounterRig = LoadObject<UCameraRigAsset>(nullptr, *CTAssetPaths::Resolve(TEXT("Cameras/CameraRig_CTParryCounter.CameraRig_CTParryCounter")));
    Shot.Start(Cast<APawn>(Context.Avatar), Context.Event.GameplayEvent.Target.Get(), CounterRig);
    GetWorld()->GetTimerManager().SetTimer(CameraTimer, this, &ThisClass::StopCamera,
        FMath::Max(.05f, PlayingMontage->GetPlayLength() - .3f), false);
}

void UCTAction_PlayDefense::StopCamera()
{
    Shot.Stop();
}

void FCTPairShot::Start(const APawn* Pawn, const AActor* Victim, const UCameraRigAsset* Rig)
{
    auto* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    if (!Controller || !Controller->IsLocalController()) return;
    auto* Manager = Controller->PlayerCameraManager.Get();
    if (Manager && IsValid(Victim) && Victim != Pawn)
    {
        auto Type = UCTCounterCameraModifier::StaticClass();
        auto* Modifier = Manager->FindCameraModifierByClass(Type);
        PairCamera = Cast<UCTCounterCameraModifier>(Modifier ? Modifier : Manager->AddNewCameraModifier(Type));
        if (PairCamera.IsValid()) PairCamera->BeginShot(Pawn, Victim);
    }
    AActor* Target = Controller->GetViewTarget();
    auto* Camera = Target ? Target->FindComponentByClass<UGameplayCameraComponentBase>() : nullptr;
    IGameplayCameraSystemHost* Host = Cast<IGameplayCameraSystemHost>(Controller->PlayerCameraManager);
    Host = Host ? Host : Camera;
    const auto CameraContext = Camera ? Camera->GetEvaluationContext() : nullptr;
    if (!Host || !Host->HasCameraSystem() || !CameraContext || !CameraContext->GetInitialResult().bIsValid)
    {
        return;
    }
    const auto Service = Host->GetCameraSystemEvaluator()->FindEvaluationService<UE::Cameras::FCameraModifierService>();
    if (Service && Rig)
    {
        CameraService = Service;
        if (PairCamera.IsValid()) PairCamera->CaptureShakes(*Service, CameraContext.ToSharedRef());
        CameraId = Service->StartCameraModifierRig(Rig, CameraContext.ToSharedRef(), ECameraRigLayer::Visual, 100);
    }
}

void FCTPairShot::Stop()
{
    if (const auto Service = CameraService.Pin(); Service && CameraId)
    {
        Service->StopCameraModifierRig(CameraId);
    }
    if (PairCamera.IsValid()) PairCamera->EndShot(CameraService.Pin().Get());
    PairCamera.Reset();
    CameraService.Reset();
    CameraId = {};
}

bool UCTCondition_BlockHeld::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    const auto* ASC = Cast<UCTAbilitySystemComponent>(Context.ASC);
    return ASC && ASC->IsInputTagHeld(CTGameplayTags::InputBlock);
}

bool UCTCondition_ResumeBlock::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    const auto* Block = Cast<UCTGA_Block>(Context.Ability);
    return Block && Block->bResumeBlock;
}
