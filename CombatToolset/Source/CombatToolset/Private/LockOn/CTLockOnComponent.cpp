#include "LockOn/CTLockOnComponent.h"

#include "AbilitySystemComponent.h"
#include "Blueprint/UserWidget.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/WidgetComponent.h"
#include "Core/CameraEvaluationContext.h"
#include "Core/CameraSystemEvaluator.h"
#include "CTGameplayTags.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameplayCameraComponentBase.h"
#include "GameFramework/IGameplayCameraSystemHost.h"
#include "GameFramework/PlayerController.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "Hitbox/CTHitLibrary.h"
#include "LockOn/CTLockOnInterfaces.h"
#include "LockOn/CTLockOnLibrary.h"
#include "Net/UnrealNetwork.h"
#include "Services/CameraModifierService.h"

DEFINE_LOG_CATEGORY_STATIC(LogCTLockOn, Log, All);

namespace
{
UAbilitySystemComponent* FindLockOnASC(AActor* Actor)
{
    return UCTHitLibrary::FindAbilitySystem(Actor);
}

bool IsLockOnOwnerDead(AActor* Actor)
{
    const auto* ASC = FindLockOnASC(Actor);
    return ASC && ASC->HasMatchingGameplayTag(CTGameplayTags::Dead);
}
}

UCTLockOnComponent::UCTLockOnComponent()
{
    SetIsReplicatedByDefault(true);
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UCTLockOnComponent::BeginPlay()
{
    Super::BeginPlay();
    if (auto* Pawn = Cast<APawn>(GetOwner()))
    {
        Pawn->ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::HandleControllerChanged);
        if (auto* Movement = Pawn->GetMovementComponent())
        {
            Movement->AddTickPrerequisiteComponent(this);
        }
    }
    RefreshInputBinding();
}

void UCTLockOnComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    bEndingPlay = true;
    if (auto* ASC = OwnerASC.Get())
    {
        ASC->UnregisterGameplayTagEvent(OwnerDeadHandle, CTGameplayTags::Dead);
    }
    EndLockOn(ECTLockOnEndReason::Cleanup);
    if (GetOwner()->HasAuthority())
    {
        SetServerTarget(nullptr);
    }
    if (auto* Pawn = Cast<APawn>(GetOwner()))
    {
        Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleControllerChanged);
        if (auto* Movement = Pawn->GetMovementComponent())
        {
            Movement->RemoveTickPrerequisiteComponent(this);
        }
    }
    ClearInputBinding();
    if (TargetWidget)
    {
        TargetWidget->DestroyComponent();
        TargetWidget = nullptr;
    }
    Super::EndPlay(EndPlayReason);
}

void UCTLockOnComponent::HandleControllerChanged(APawn*, AController*, AController*)
{
    EndLockOn(ECTLockOnEndReason::Cleanup);
    if (GetOwner()->HasAuthority())
    {
        SetServerTarget(nullptr);
    }
    ClearInputBinding();
    RefreshInputBinding();
}

APlayerController* UCTLockOnComponent::GetLocalController() const
{
    const auto* Pawn = Cast<APawn>(GetOwner());
    auto* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    return Controller && Controller->IsLocalController() && Controller->GetPawn() == Pawn ? Controller : nullptr;
}

void UCTLockOnComponent::RefreshInputBinding()
{
    auto* Controller = GetLocalController();
    auto* Input = Controller ? Cast<UEnhancedInputComponent>(GetOwner()->InputComponent) : nullptr;
    if (BoundController.Get() != Controller || BoundInput.Get() != Input)
    {
        ClearInputBinding();
        if (!Controller)
        {
            return;
        }
        BoundController = Controller;
        AddTickPrerequisiteActor(Controller);
        BoundInput = Input;
        if (Input && LockOnAction)
        {
            InputHandles.Add(Input->BindAction(LockOnAction, ETriggerEvent::Started, this, &ThisClass::ToggleLockOn).GetHandle());
        }
        if (Input && SwitchAction)
        {
            InputHandles.Add(Input->BindAction(SwitchAction, ETriggerEvent::Triggered, this, &ThisClass::HandleSwitch).GetHandle());
            InputHandles.Add(Input->BindAction(SwitchAction, ETriggerEvent::Completed, this, &ThisClass::ResetFlick).GetHandle());
            InputHandles.Add(Input->BindAction(SwitchAction, ETriggerEvent::Canceled, this, &ThisClass::ResetFlick).GetHandle());
        }
    }
}

void UCTLockOnComponent::ClearInputBinding()
{
    if (auto* Input = BoundInput.Get())
    {
        for (const uint32 Handle : InputHandles)
        {
            Input->RemoveBindingByHandle(Handle);
        }
    }
    if (auto* Controller = BoundController.Get())
    {
        RemoveTickPrerequisiteActor(Controller);
    }
    InputHandles.Reset();
    BoundInput.Reset();
    BoundController.Reset();
    bFlickLatched = false;
}

void UCTLockOnComponent::SetCounterVictim(bool bActive)
{
    // Only the victim gives up the lock. Counter is shared with the executing player.
    bCounterVictim = bActive;
    if (!bActive) return;

    EndLockOn(ECTLockOnEndReason::CounterVictim);
    if (GetOwner()->HasAuthority())
    {
        SetServerTarget(nullptr);
        UpdateStrafe();
    }
}

void UCTLockOnComponent::ToggleLockOn()
{
    if (bLocallyLocked)
    {
        EndLockOn(ECTLockOnEndReason::Manual);
    }
    else if (!bCounterVictim && !bEndingPlay && !IsLockOnOwnerDead(GetOwner()))
    {
        if (AActor* Target = SearchTarget())
        {
            BeginLockOn(Target);
        }
    }
}

void UCTLockOnComponent::ResetFlick()
{
    if (const auto* Controller = GetLocalController();
        !Controller || FMath::Abs(Controller->GetInputAnalogKeyState(EKeys::Gamepad_RightX)) <= FlickResetThreshold)
    {
        bFlickLatched = false;
    }
}

void UCTLockOnComponent::HandleSwitch(const FInputActionValue&)
{
    const auto* Controller = GetLocalController();
    if (!Controller)
    {
        return;
    }
    ResetFlick();
    const float Stick = Controller->GetInputAnalogKeyState(EKeys::Gamepad_RightX);
    const bool bFlick = !bFlickLatched && FMath::Abs(Stick) > FlickThreshold;
    if (bFlick)
    {
        bFlickLatched = true;
    }
    if (!bLocallyLocked)
    {
        return;
    }

    const float Wheel = Controller->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
    if (!FMath::IsNearlyZero(Wheel))
    {
        SwitchTarget(Wheel * (bInvertWheelSwitch ? -1.f : 1.f) > 0.f ? 1 : -1);
    }
    else if (bFlick)
    {
        SwitchTarget(Stick > 0.f ? 1 : -1);
    }
}

void UCTLockOnComponent::SwitchTarget(int32 Direction)
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now - LastSwitchTime >= SwitchCooldown)
    {
        LastSwitchTime = Now;
        if (AActor* Target = SearchTarget(LocalTarget.Get(), Direction))
        {
            ChangeTarget(Target);
        }
    }
}

AActor* UCTLockOnComponent::SearchTarget(AActor* Excluded, int32 Direction) const
{
    const auto* Controller = GetLocalController();
    const ULocalPlayer* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
    FSceneViewProjectionData Projection;
    if (!Player || !Player->ViewportClient || !Player->ViewportClient->Viewport ||
        !Player->GetProjectionData(Player->ViewportClient->Viewport, Projection))
    {
        return nullptr;
    }
    const FIntRect Rect = Projection.GetConstrainedViewRect();
    const FVector2D Margin(Rect.Width() * 0.05, Rect.Height() * 0.05);
    const FMatrix ViewProjection = Projection.ComputeViewProjectionMatrix();
    const auto Project = [&](FVector Location, FVector2D& Screen)
    {
        return FSceneView::ProjectWorldToScreen(Location, Rect, ViewProjection, Screen);
    };

    FVector2D CurrentScreen = FVector2D::ZeroVector;
    if (Direction && (!IsValid(Excluded) ||
        !Project(UCTLockOnLibrary::ResolvePoint(Excluded, LockOnSocketName).GetLocation(), CurrentScreen)))
    {
        return nullptr;
    }
    FVector ViewLocation;
    FRotator ViewRotation;
    Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
    TArray<FOverlapResult> Overlaps;
    FCollisionObjectQueryParams Objects;
    Objects.AddObjectTypesToQuery(SearchChannel);
    GetWorld()->OverlapMultiByObjectType(Overlaps, GetOwner()->GetActorLocation(), FQuat::Identity, Objects,
        FCollisionShape::MakeSphere(MaxLockDistance), FCollisionQueryParams(SCENE_QUERY_STAT(CTLockOnSearch), false, GetOwner()));

    AActor* Best = nullptr;
    double BestScore = TNumericLimits<double>::Max();
    TSet<AActor*> Visited;
    for (const auto& Overlap : Overlaps)
    {
        AActor* Target = Overlap.GetActor();
        if (Target == Excluded || Visited.Contains(Target) || !UCTLockOnLibrary::IsEligibleTarget(GetOwner(), Target))
        {
            continue;
        }
        Visited.Add(Target);
        const FVector Point = UCTLockOnLibrary::ResolvePoint(Target, LockOnSocketName).GetLocation();
        const FVector ViewDelta = Point - ViewLocation;
        const double Distance = ViewDelta.Size();
        if (Distance > MaxLockDistance)
        {
            continue;
        }
        const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
            FVector::DotProduct(ViewDelta.GetSafeNormal(), ViewRotation.Vector()), -1.0, 1.0)));
        FVector2D Screen;
        if ((!Direction && Angle > MaxSearchAngle) || !Project(Point, Screen) ||
            Screen.X < Rect.Min.X + Margin.X || Screen.X > Rect.Max.X - Margin.X ||
            Screen.Y < Rect.Min.Y + Margin.Y || Screen.Y > Rect.Max.Y - Margin.Y)
        {
            continue;
        }

        const double Score = Direction ? UCTLockOnLibrary::ScoreSwitch(CurrentScreen, Screen, Direction) :
            UCTLockOnLibrary::ScoreTarget(Angle, Distance, MaxSearchAngle, MaxLockDistance, AngleWeight, DistanceWeight);
        if (Score < BestScore && HasLineOfSight(Target, ViewLocation, Point))
        {
            Best = Target;
            BestScore = Score;
        }
    }
    return Best;
}

bool UCTLockOnComponent::HasLineOfSight(AActor* Target, FVector ViewLocation, FVector Point) const
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(CTLockOnSight), false, GetOwner());
    Query.AddIgnoredActor(Target);
    return !GetWorld()->LineTraceTestByChannel(ViewLocation, Point, SightChannel, Query);
}

void UCTLockOnComponent::BeginLockOn(AActor* Target)
{
    auto* Controller = GetLocalController();
    if (bCounterVictim || !Controller || !IsValid(Target))
    {
        return;
    }
    bLocallyLocked = true;
    if (!GetOwner()->Implements<UCTLockOnMovementInterface>() && !bWarnedMissingMovementInterface)
    {
        UE_LOG(LogCTLockOn, Warning, TEXT("%s has no lock-on movement interface"), *GetNameSafe(GetOwner()));
        bWarnedMissingMovementInterface = true;
    }
    UpdateStrafe();
    AppliedRotation = Controller->GetControlRotation();
    PlayerPitch = 0.f;
    LastSwitchTime = -1.e10;
    StartCameraModifier(Controller);
    ChangeTarget(Target);
}

void UCTLockOnComponent::EndLockOn(ECTLockOnEndReason Reason)
{
    if (!bLocallyLocked)
    {
        return;
    }
    bLocallyLocked = false;
    AActor* Old = LocalTarget.Get();
    UnwatchTarget();
    LocalTarget.Reset();
    UpdateStrafe();
    StopCameraModifier(Reason == ECTLockOnEndReason::Cleanup);
    if (TargetWidget)
    {
        TargetWidget->SetVisibility(false);
    }
    if (GetOwner()->HasAuthority() || GetLocalController())
    {
        ServerSetLockOnTarget(nullptr);
    }
    OnLockOnTargetChanged.Broadcast(nullptr, Old);
    OnLockOnEnded.Broadcast(Reason);
}

void UCTLockOnComponent::ChangeTarget(AActor* Target)
{
    AActor* Old = LocalTarget.Get();
    UnwatchTarget();
    LocalTarget = Target;
    LostSightTime = 0.f;
    Target->OnEndPlay.AddDynamic(this, &ThisClass::HandleTargetEndPlay);
    if (auto* ASC = FindLockOnASC(Target))
    {
        TargetASC = ASC;
        TargetDeadHandle = ASC->RegisterGameplayTagEvent(CTGameplayTags::Dead).AddUObject(this, &ThisClass::HandleTargetTag);
        TargetUntargetableHandle = ASC->RegisterGameplayTagEvent(CTGameplayTags::Untargetable).AddUObject(this, &ThisClass::HandleTargetTag);
    }
    UpdateWidget();
    ServerSetLockOnTarget(Target);
    OnLockOnTargetChanged.Broadcast(Target, Old);
}

void UCTLockOnComponent::UnwatchTarget()
{
    if (auto* ASC = TargetASC.Get())
    {
        ASC->UnregisterGameplayTagEvent(TargetDeadHandle, CTGameplayTags::Dead);
        ASC->UnregisterGameplayTagEvent(TargetUntargetableHandle, CTGameplayTags::Untargetable);
    }
    if (auto* Target = LocalTarget.Get())
    {
        Target->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleTargetEndPlay);
    }
    TargetASC.Reset();
    TargetDeadHandle.Reset();
    TargetUntargetableHandle.Reset();
}

void UCTLockOnComponent::RecoverTarget(AActor* Excluded)
{
    if (IsLockOnOwnerDead(GetOwner()))
    {
        EndLockOn(ECTLockOnEndReason::OwnerDead);
    }
    else if (AActor* Replacement = SearchTarget(Excluded))
    {
        ChangeTarget(Replacement);
    }
    else
    {
        EndLockOn(ECTLockOnEndReason::TargetLost);
    }
}

void UCTLockOnComponent::HandleTargetEndPlay(AActor* Actor, EEndPlayReason::Type Reason)
{
    if (Reason == EEndPlayReason::Destroyed || Reason == EEndPlayReason::RemovedFromWorld)
    {
        RecoverTarget(Actor);
    }
    else
    {
        EndLockOn(ECTLockOnEndReason::Cleanup);
    }
}

void UCTLockOnComponent::HandleTargetTag(FGameplayTag, int32 Count)
{
    if (Count > 0 && bLocallyLocked && !UCTLockOnLibrary::IsEligibleTarget(GetOwner(), LocalTarget.Get(), true))
    {
        RecoverTarget(LocalTarget.Get());
    }
}

void UCTLockOnComponent::HandleOwnerDead(FGameplayTag, int32 Count)
{
    if (Count > 0)
    {
        EndLockOn(ECTLockOnEndReason::OwnerDead);
        if (GetOwner()->HasAuthority())
        {
            SetServerTarget(nullptr);
        }
    }
}

void UCTLockOnComponent::UpdateWidget()
{
    if (!TargetWidget && LockOnWidgetClass)
    {
        TargetWidget = NewObject<UWidgetComponent>(GetOwner());
        TargetWidget->SetWidgetSpace(EWidgetSpace::Screen);
        TargetWidget->SetWidgetClass(LockOnWidgetClass);
        TargetWidget->SetDrawSize(WidgetDrawSize);
        TargetWidget->SetOwnerPlayer(GetLocalController()->GetLocalPlayer());
        TargetWidget->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        TargetWidget->RegisterComponent();
    }
    if (TargetWidget)
    {
        const auto Point = UCTLockOnLibrary::ResolvePoint(LocalTarget.Get(), LockOnSocketName);
        // Cross-actor component attachment makes the player an attached actor of the target.
        TargetWidget->SetWorldLocation(Point.GetLocation());
        TargetWidget->SetVisibility(true);
    }
}

void UCTLockOnComponent::StartCameraModifier(APlayerController* Controller)
{
    if (!LockOnCameraRig)
    {
        return;
    }

    // The active evaluator can live on the camera manager or a Gameplay Camera component.
    AActor* ViewTarget = Controller->GetViewTarget();
    auto* Camera = ViewTarget ? ViewTarget->FindComponentByClass<UGameplayCameraComponentBase>() : nullptr;
    IGameplayCameraSystemHost* Host = Cast<IGameplayCameraSystemHost>(Controller->PlayerCameraManager);
    if (!Host)
    {
        Host = Camera;
    }
    if (Camera && Host && Host->HasCameraSystem())
    {
        const auto Evaluator = Host->GetCameraSystemEvaluator();
        const auto Service = Evaluator->FindEvaluationService<UE::Cameras::FCameraModifierService>();
        const auto Context = Camera->GetEvaluationContext();
        if (Service && Context && Context->GetInitialResult().bIsValid)
        {
            CameraModifier = Service;
            CameraRigID = Service->StartCameraModifierRig(LockOnCameraRig, Context.ToSharedRef(), ECameraRigLayer::Visual);
        }
    }
}

void UCTLockOnComponent::StopCameraModifier(bool bImmediately)
{
    if (const auto Service = CameraModifier.Pin(); Service && CameraRigID)
    {
        Service->StopCameraModifierRig(CameraRigID, bImmediately);
    }
    CameraRigID = {};
    CameraModifier.Reset();
}

void UCTLockOnComponent::PreserveStrafeOverride()
{
    const bool bCurrent = ICTLockOnMovementInterface::Execute_GetWantsToStrafe(GetOwner());
    if (bCurrent != bAppliedStrafe)
    {
        bStrafeBeforeOverride = bCurrent;
    }
}

void UCTLockOnComponent::UpdateStrafe()
{
    // Keep tracking target changes, but don't treat a cinematic rotation lock
    // as a new movement preference or overwrite it during the paired animation.
    if (ControlLockDepth > 0) return;
    AActor* Owner = GetOwner();
    if (!Owner->Implements<UCTLockOnMovementInterface>())
    {
        return;
    }
    const bool bLocal = GetLocalController() != nullptr;
    const auto* ASC = (bLocal || bApplyReplicatedStrafe) ? FindLockOnASC(Owner) : nullptr;
    const bool bForceStrafe = ASC && ASC->HasMatchingGameplayTag(CTGameplayTags::ForceStrafe);
    const bool bLocked = (!bLocal && bApplyReplicatedStrafe) ? IsValid(ServerLockOnTarget) : bLocallyLocked;
    const bool bOverride = !bCounterVictim && (bLocked || bForceStrafe);
    if (bOverridingStrafe)
    {
        PreserveStrafeOverride();
        if (!bOverride)
        {
            ICTLockOnMovementInterface::Execute_SetWantsToStrafe(Owner, bStrafeBeforeOverride);
        }
    }
    else if (bOverride)
    {
        bStrafeBeforeOverride = ICTLockOnMovementInterface::Execute_GetWantsToStrafe(Owner);
    }
    bOverridingStrafe = bOverride;
    if (bOverride)
    {
        const auto* Pawn = CastChecked<APawn>(Owner);
        const bool bSprinting = ICTLockOnMovementInterface::Execute_GetWantsToSprint(Owner) &&
            Pawn->GetPendingMovementInputVector().SizeSquared2D() > FMath::Square(0.1);
        bAppliedStrafe = bForceStrafe || !bSprinting;
        if (ICTLockOnMovementInterface::Execute_GetWantsToStrafe(Owner) != bAppliedStrafe)
        {
            ICTLockOnMovementInterface::Execute_SetWantsToStrafe(Owner, bAppliedStrafe);
        }
    }
}

void UCTLockOnComponent::UpdateControlRotation(APlayerController& Controller, FVector Point, float DeltaTime)
{
    const FRotator InputRotation = Controller.GetControlRotation().GetNormalized();
    PlayerPitch = FMath::Clamp(PlayerPitch +
        FRotator::NormalizeAxis(InputRotation.Pitch - AppliedRotation.Pitch), -PlayerPitchRange, PlayerPitchRange);
    FRotator Desired = (Point - GetOwner()->GetActorLocation()).Rotation();
    Desired.Pitch += PitchOffset + PlayerPitch;
    if (const auto* Manager = Controller.PlayerCameraManager.Get())
    {
        Desired.Pitch = FMath::Clamp(Desired.Pitch, Manager->ViewPitchMin, Manager->ViewPitchMax);
    }
    AppliedRotation = FMath::RInterpTo(AppliedRotation, Desired, DeltaTime, YawInterpSpeed);
    Controller.SetControlRotation(AppliedRotation);
}

void UCTLockOnComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTick)
{
    Super::TickComponent(DeltaTime, TickType, ThisTick);
    RefreshInputBinding();
    const bool bAuthority = GetOwner()->HasAuthority();
    UAbilitySystemComponent* ASC = (bAuthority || GetLocalController()) ? FindLockOnASC(GetOwner()) : nullptr;
    if (OwnerASC.Get() != ASC)
    {
        if (auto* PreviousASC = OwnerASC.Get())
        {
            PreviousASC->UnregisterGameplayTagEvent(OwnerDeadHandle, CTGameplayTags::Dead);
        }
        OwnerASC = ASC;
        OwnerDeadHandle.Reset();
        if (ASC)
        {
            OwnerDeadHandle = ASC->RegisterGameplayTagEvent(CTGameplayTags::Dead).AddUObject(this, &ThisClass::HandleOwnerDead);
        }
    }
    if (bAuthority && (ServerLockOnTarget || TaggedServerASC.IsValid()) && (IsLockOnOwnerDead(GetOwner()) ||
        !UCTLockOnLibrary::IsEligibleTarget(GetOwner(), ServerLockOnTarget, true)))
    {
        SetServerTarget(nullptr);
    }

    UpdateStrafe();
    if (!bLocallyLocked)
    {
        return;
    }
    auto* Controller = GetLocalController();
    AActor* Target = LocalTarget.Get();
    if (!Controller)
    {
        EndLockOn(ECTLockOnEndReason::Cleanup);
    }
    else if (IsLockOnOwnerDead(GetOwner()))
    {
        EndLockOn(ECTLockOnEndReason::OwnerDead);
    }
    else if (!UCTLockOnLibrary::IsEligibleTarget(GetOwner(), Target, true))
    {
        RecoverTarget(Target);
    }
    else if (FVector::DistSquared(GetOwner()->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(BreakDistance))
    {
        EndLockOn(ECTLockOnEndReason::OutOfRange);
    }
    else
    {
        const FVector Point = GetLockOnPointLocation();
        if (TargetWidget) TargetWidget->SetWorldLocation(Point);
        FVector ViewLocation;
        FRotator ViewRotation;
        Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
        if (HasLineOfSight(Target, ViewLocation, Point))
        {
            LostSightTime = 0.f;
        }
        else if ((LostSightTime += DeltaTime) > LostSightTimeout)
        {
            EndLockOn(ECTLockOnEndReason::LostSight);
            return;
        }
        if (!CameraRigID)
        {
            StartCameraModifier(Controller);
        }
        UpdateControlRotation(*Controller, Point, DeltaTime);
    }
}

AActor* UCTLockOnComponent::GetLockOnTarget() const
{
    return GetLocalController() ? LocalTarget.Get() : ServerLockOnTarget.Get();
}

FVector UCTLockOnComponent::GetLockOnPointLocation() const
{
    return UCTLockOnLibrary::ResolvePoint(GetLockOnTarget(), LockOnSocketName).GetLocation();
}

void UCTLockOnComponent::ServerSetLockOnTarget_Implementation(AActor* Target)
{
    if (Target && (bCounterVictim || IsLockOnOwnerDead(GetOwner()) || !UCTLockOnLibrary::IsEligibleTarget(GetOwner(), Target) ||
        FVector::DistSquared(GetOwner()->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(BreakDistance * 1.25)))
    {
        UE_LOG(LogCTLockOn, Verbose, TEXT("Rejected lock-on target %s for %s"), *GetNameSafe(Target), *GetNameSafe(GetOwner()));
        Target = nullptr;
    }
    SetServerTarget(Target);
}

void UCTLockOnComponent::SetServerTarget(AActor* Target)
{
    auto* ASC = Target ? FindLockOnASC(GetOwner()) : nullptr;
    if (TaggedServerASC.Get() != ASC)
    {
        if (auto* Old = TaggedServerASC.Get())
        {
            Old->RemoveLooseGameplayTag(CTGameplayTags::LockOn, 1, EGameplayTagReplicationState::TagOnly);
        }
        if (ASC)
        {
            ASC->AddLooseGameplayTag(CTGameplayTags::LockOn, 1, EGameplayTagReplicationState::TagOnly);
        }
        TaggedServerASC = ASC;
    }
    if (ServerLockOnTarget != Target)
    {
        ServerLockOnTarget = Target;
        GetOwner()->ForceNetUpdate();
    }
}

void UCTLockOnComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(UCTLockOnComponent, ServerLockOnTarget, COND_SkipOwner);
}
