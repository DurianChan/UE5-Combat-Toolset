#include "Defense/CTDefenseActions.h"
#include "CTAssetPaths.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Core/CameraRigAsset.h"
#include "Core/CameraShakeAsset.h"
#include "Core/ShakeCameraNode.h"
#include "Core/CameraSystemEvaluator.h"
#include "Core/RootCameraNode.h"
#include "GameFramework/GameplayCameraComponentBase.h"
#include "GameFramework/IGameplayCameraSystemHost.h"
#include "Services/CameraShakeService.h"

namespace UE::Cameras
{
class FCTCounterShakeCaptureEvaluator : public FCameraNodeEvaluator
{
    UE_DECLARE_CAMERA_NODE_EVALUATOR(COMBATTOOLSET_API, FCTCounterShakeCaptureEvaluator)
    virtual void OnRun(const FCameraNodeEvaluationParams& Params, FCameraNodeEvaluationResult& Result) override
    {
        if (Params.IsStatelessEvaluation() || !Params.Evaluator) return;
        const auto* Node = GetCameraNodeAs<UCTCounterShakeCaptureNode>();
        const auto& Before = Params.Evaluator->GetRootNodeEvaluator()->GetPreVisualLayerResult();
        Node->LocalDelta = Result.CameraPose.GetTransform().GetRelativeTransform(Before.CameraPose.GetTransform());
        Node->Frame = GFrameCounter;
    }
};
UE_DEFINE_CAMERA_NODE_EVALUATOR(FCTCounterShakeCaptureEvaluator)
}

FCameraNodeEvaluatorPtr UCTCounterShakeCaptureNode::OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const
{
    return Builder.BuildEvaluator<UE::Cameras::FCTCounterShakeCaptureEvaluator>();
}

void UCTCounterCameraModifier::CaptureShakes(UE::Cameras::FCameraModifierService& Service, TSharedRef<UE::Cameras::FCameraEvaluationContext> Context)
{
    if (!CaptureRig)
    {
        CaptureRig = NewObject<UCameraRigAsset>(this, NAME_None, RF_Transient);
        CaptureRig->RootNode = NewObject<UCTCounterShakeCaptureNode>(CaptureRig);
        CaptureRig->BuildCameraRig();
    }
    // UE 5.7 places its shake service at order 0. Normal modifier rigs start at 100.
    CaptureId = Service.StartCameraModifierRig(CaptureRig, Context, ECameraRigLayer::Visual,
        1 - Service.GetFirstBlendStackOrderKey());
}

void UCTCounterCameraModifier::EndShot(UE::Cameras::FCameraModifierService* Service)
{
    if (Service && CaptureId) Service->StopCameraModifierRig(CaptureId, true);
    CaptureId = {};
    AppliedShakeDegrees = 0.;
    DisableModifier();
}

APlayerController* UCTCounterCameraModifier::LocalAttacker(const AActor* Actor)
{
    const auto* Pawn = Cast<APawn>(Actor);
    auto* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    return PC && PC->IsLocalPlayerController() && PC->GetPawn() == Pawn &&
        PC->PlayerCameraManager && PC->GetViewTarget() == Pawn ? PC : nullptr;
}

void UCTCounterCameraModifier::PlayImpact(const AActor* Attacker, UCameraShakeAsset* Asset, float Scale)
{
    using namespace UE::Cameras;
    auto* OwnerPC = LocalAttacker(Attacker);
    if (!OwnerPC || !Asset || !Asset->RootNode || Scale <= 0.f) return;
    auto& PC = *OwnerPC;
    auto* Host = Cast<IGameplayCameraSystemHost>(PC.PlayerCameraManager);
    if ((!Host || !Host->HasCameraSystem()) && PC.GetViewTarget())
        Host = PC.GetViewTarget()->FindComponentByClass<UGameplayCameraComponentBase>();
    if (!Host || !Host->HasCameraSystem()) return;
    if (auto Service = Host->GetCameraSystemEvaluator()->FindEvaluationService<FCameraShakeService>())
    {
        FStartCameraShakeParams Params;
        Params.CameraShake = Asset;
        // UE 5.7's envelope scales once when combining child deltas and again in ApplyDelta.
        // Keep the table multiplier linear for an envelope wrapping a single noise source.
        static const FName EnvelopeClass(TEXT("EnvelopeShakeCameraNode"));
        Params.ShakeScale = Asset->RootNode->GetClass()->GetFName() == EnvelopeClass ? FMath::Sqrt(Scale) : Scale;
        Service->StartCameraShake(Params);
    }
}

namespace
{
FVector CounterChest(const AActor* Actor)
{
    const auto* Character = Cast<ACharacter>(Actor);
    const auto* Mesh = Character ? Character->GetMesh() : nullptr;
    static const FName Spine(TEXT("spine_05"));
    return Mesh && Mesh->DoesSocketExist(Spine) ? Mesh->GetSocketLocation(Spine) : Actor->GetActorLocation();
}
}

UCTCounterCameraModifier::UCTCounterCameraModifier()
{
    const FString Package = CTAssetPaths::Resolve(TEXT("Cameras/M_ExecutionOccluder"));
    if (FPackageName::DoesPackageExist(Package))
    {
        OcclusionMaterial = LoadObject<UMaterialInterface>(nullptr, *(Package + TEXT(".M_ExecutionOccluder")));
    }
    Priority = 30;
    AlphaInTime = .28f;
    AlphaOutTime = .4f;
}

void UCTCounterCameraModifier::DisableModifier(bool bImmediate)
{
    Super::DisableModifier(bImmediate);
    if (bImmediate) RestoreOccluders({});
}

void UCTCounterCameraModifier::RestoreOccluders(const TSet<UMeshComponent*>& Keep)
{
    for (int32 I = Occluded.Num()-1; I >= 0; --I)
    {
        auto& Entry = Occluded[I];
        auto* Mesh = Entry.Mesh.Get();
        if (Mesh && Keep.Contains(Mesh)) continue;
        if (Mesh)
        {
            // Respect equipment, dissolve and other material changes during the shot.
            for (int32 Slot = 0; Slot < Entry.Overrides.Num(); ++Slot)
                if (Mesh->GetMaterial(Slot) == OcclusionMaterial)
                    Mesh->SetMaterial(Slot, Entry.Overrides[Slot]);
        }
        Occluded.RemoveAtSwap(I);
    }
}

void UCTCounterCameraModifier::UpdateOcclusion(const FVector& Eye, const FVector& A, const FVector& B)
{
    if (!OcclusionMaterial) return;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(CTExecutionCamera), false);
    for (const auto* Actor : {Player.Get(), Victim.Get()})
    {
        Query.AddIgnoredActor(Actor);
        TArray<AActor*> Attachments;
        Actor->GetAttachedActors(Attachments, true, true);
        Query.AddIgnoredActors(Attachments);
    }
    TSet<UMeshComponent*> Blocking;
    TArray<FHitResult> Hits;
    // Object queries collect every layer of cover, including obstacles behind the first wall.
    for (const FVector& Target : {A, B, Focus})
    {
        GetWorld()->SweepMultiByObjectType(Hits, Eye, Target, FQuat::Identity,
            FCollisionObjectQueryParams::AllObjects, FCollisionShape::MakeSphere(14.f), Query);
        for (const FHitResult& Hit : Hits)
        {
            auto* Component = Hit.GetComponent();
            if (!Component) continue;
            auto* Mesh = Cast<UMeshComponent>(Component);
            if (auto* Other = Cast<ACharacter>(Hit.GetActor()))
                Mesh = Other->GetMesh();
            else if (Component->GetCollisionResponseToChannel(ECC_Camera) != ECR_Block)
                continue;
            if (Mesh && Mesh->IsVisible() && (Mesh->IsA<UStaticMeshComponent>() || Mesh->IsA<USkinnedMeshComponent>()))
                Blocking.Add(Mesh);
        }
    }
    RestoreOccluders(Blocking);
    for (auto* Mesh : Blocking)
    {
        if (Occluded.ContainsByPredicate([Mesh](const FCTOccludedMesh& Entry){ return Entry.Mesh.Get()==Mesh; })) continue;
        auto& Entry = Occluded.AddDefaulted_GetRef();
        Entry.Mesh = Mesh;
        const int32 Count = Mesh->GetNumMaterials();
        Entry.Overrides.Reserve(Count);
        for (int32 Slot = 0; Slot < Count; ++Slot)
        {
            Entry.Overrides.Add(Mesh->OverrideMaterials.IsValidIndex(Slot) ? Mesh->OverrideMaterials[Slot].Get() : nullptr);
            Mesh->SetMaterial(Slot, OcclusionMaterial);
        }
    }
}

void UCTCounterCameraModifier::BeginShot(const AActor* InPlayer, const AActor* InVictim)
{
    RestoreOccluders({});
    Player = InPlayer;
    Victim = InVictim;
    Elapsed = 0.f;
    Focus = (CounterChest(InPlayer) + CounterChest(InVictim)) * .5;
    const FVector Forward = InPlayer->GetActorForwardVector().GetSafeNormal2D();
    const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
    const double Side = FVector::DotProduct(CameraOwner->GetCameraLocation() - Focus, Right) < 0 ? -1. : 1.;
    // Stay on one side of the action even when the attacker's torso turns.
    ViewDirection = (Forward * .38 - Right * Side).GetSafeNormal();
    EnableModifier();
}

bool UCTCounterCameraModifier::ModifyCamera(float DeltaTime, FMinimalViewInfo& POV)
{
    if (!Player.IsValid() || !Victim.IsValid() || CameraOwner->GetViewTarget() != Player.Get())
    {
        DisableModifier(true);
        return false;
    }
    AppliedShakeDegrees = 0.;
    Super::ModifyCamera(DeltaTime, POV);
    if (Alpha <= 0.f) return false;
    Elapsed += DeltaTime;
    const FVector A = CounterChest(Player.Get()), B = CounterChest(Victim.Get());
    Focus = FMath::VInterpTo(Focus, (A+B)*.5 - FVector(0,0,10), DeltaTime, 12.f);
    int32 Width = 0, Height = 0;
    if (auto* PC = CameraOwner->GetOwningPlayerController()) PC->GetViewportSize(Width, Height);
    const double Aspect = Width > 0 && Height > 0 ? double(Width)/Height : 16./9.;
    const double Lens = FMath::Tan(FMath::DegreesToRadians(POV.FOV * .5));
    const double Push = FMath::SmoothStep(.15f,.65f,Elapsed) - FMath::SmoothStep(.85f,1.8f,Elapsed);
    const double Distance = FMath::Max3(242. - 32.*Push, (FVector::Dist(A,B)*.5+60.)/Lens, 70.*Aspect/Lens);
    const double Weight = FMath::SmoothStep(0.f,1.f,Alpha);
    // Preserve the silhouette through the fast cut. Keep the player's normal settings outside this shot.
    FPostProcessSettings Settings;
    Settings.bOverride_MotionBlurAmount = true;
    Settings.MotionBlurAmount = .08f;
    CameraOwner->AddCachedPPBlend(Settings, Weight, VTBlendOrder_Override);
    // Blend along an arc instead of cutting through either character.
    const FVector Original = POV.Location - Focus;
    const FQuat Orbit = FQuat::Slerp(Original.Rotation().Quaternion(),
        (-ViewDirection + FVector(0,0,.22)).Rotation().Quaternion(), Weight);
    const FVector Eye = Focus + Orbit.GetForwardVector() * FMath::Lerp(Original.Size(),Distance,Weight);
    const FVector OriginalAim = POV.Location + POV.Rotation.Vector() * Original.Size();
    const FVector Aim = FMath::Lerp(OriginalAim, Focus, Weight);
    if (!Eye.Equals(Aim, 1.))
    {
        POV.Location = Eye;
        POV.Rotation = (Aim-Eye).Rotation();
        // At full weight the two-shot replaces the incoming POV, including its native shake.
        // Restore only the displaced portion, never the other visual rigs' offsets.
        if (CaptureId && CaptureRig)
        {
            const auto* Capture = CastChecked<UCTCounterShakeCaptureNode>(CaptureRig->RootNode);
            if (Capture->Frame == GFrameCounter)
            {
                const FQuat Base = POV.Rotation.Quaternion();
                const FQuat Shake = FQuat::Slerp(FQuat::Identity, Capture->LocalDelta.GetRotation(), Weight);
                POV.Location += Base.RotateVector(Capture->LocalDelta.GetTranslation()) * Weight;
                POV.Rotation = (Base * Shake).Rotator();
                AppliedShakeDegrees = FMath::RadiansToDegrees(Base.AngularDistance(POV.Rotation.Quaternion()));
            }
        }
    }
    // Gameplay Cameras evaluates the rig before this final two-shot and shake offset.
    UpdateOcclusion(POV.Location, A, B);
    return false;
}
