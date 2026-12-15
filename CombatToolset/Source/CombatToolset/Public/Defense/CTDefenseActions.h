#pragma once

#include "Actions/GAEBuiltinActions.h"
#include "Defense/CTDefenseTypes.h"
#include "Services/CameraModifierService.h"
#include "Camera/CameraModifier.h"
#include "Core/CameraNode.h"
#include "CTDefenseActions.generated.h"

/** Observe the visual layer immediately after native shakes, before lens/offset rigs. */
UCLASS(Transient, Hidden)
class UCTCounterShakeCaptureNode : public UCameraNode
{
    GENERATED_BODY()
public:
    mutable FTransform LocalDelta = FTransform::Identity;
    mutable uint64 Frame = 0;
protected:
    virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;
};

USTRUCT()
struct FCTOccludedMesh
{
    GENERATED_BODY()
    TWeakObjectPtr<class UMeshComponent> Mesh;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInterface>> Overrides;
};

/** Local two-shot preserving the Gameplay Cameras shake in the new view space. */
UCLASS()
class COMBATTOOLSET_API UCTCounterCameraModifier : public UCameraModifier
{
    GENERATED_BODY()
public:
    UCTCounterCameraModifier();
    static APlayerController* LocalAttacker(const AActor* Actor);
    static void PlayImpact(const AActor* Attacker, UCameraShakeAsset* Asset, float Scale);
    void CaptureShakes(UE::Cameras::FCameraModifierService& Service, TSharedRef<UE::Cameras::FCameraEvaluationContext> Context);
    void EndShot(UE::Cameras::FCameraModifierService* Service);
    double GetAppliedShakeDegrees() const { return AppliedShakeDegrees; }
    void BeginShot(const AActor* InPlayer, const AActor* InVictim);
    virtual void DisableModifier(bool bImmediate = false) override;
    virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& POV) override;
private:
    void UpdateOcclusion(const FVector& Eye, const FVector& A, const FVector& B);
    void RestoreOccluders(const TSet<UMeshComponent*>& Keep);
    UPROPERTY(Transient)
    TArray<FCTOccludedMesh> Occluded;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> OcclusionMaterial;
    TWeakObjectPtr<const AActor> Player;
    TWeakObjectPtr<const AActor> Victim;
    FVector ViewDirection = FVector::ForwardVector;
    FVector Focus = FVector::ZeroVector;
    float Elapsed = 0.f;
    double AppliedShakeDegrees = 0.;
    UPROPERTY(Transient)
    TObjectPtr<UCameraRigAsset> CaptureRig;
    FCameraRigInstanceID CaptureId;
};

struct FCTPairShot
{
    void Start(const APawn* Pawn, const AActor* Victim, const UCameraRigAsset* Rig);
    void Stop();
private:
    TWeakPtr<UE::Cameras::FCameraModifierService> CameraService;
    FCameraRigInstanceID CameraId;
    TWeakObjectPtr<UCTCounterCameraModifier> PairCamera;
};

UENUM()
enum class ECTDefensePhase : uint8
{
    BlockEnter, BlockHold, BlockHit, BlockPerfect, BlockBroken, BlockExit,
    Parry, Counter, AlignVictim, Victim, GetUp, StaggerStart, StaggerLoop, StaggerEnd
};

UCLASS(meta=(DisplayName="CT Play Defense"))
class COMBATTOOLSET_API UCTAction_PlayDefense : public UGAEAction_PlayMontage
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Defense")
    ECTDefensePhase Phase = ECTDefensePhase::BlockEnter;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag AnimationTag;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    TArray<FGameplayTag> AlternativeTags;

    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;
    virtual void OnTick_Implementation(const FGAEExecutionContext& Context, float DeltaSeconds) override;
    bool IsParryWindowOpen() const;
    void UpdateWindow(const UAnimSequenceBase* Animation, int32 Playback, ECTDefenseWindow Window, bool bBegin);

private:
    void StartCamera(const FGAEExecutionContext& Context);
    void StopCamera();

    FCTPairShot Shot;
    FCTCounterControlLock CounterControl;
    FTimerHandle CameraTimer;
    UPROPERTY(Transient)
    TObjectPtr<UAnimMontage> PlayingMontage;
    FTransform StartAlignment;
    FTransform GoalAlignment;
    float AlignmentTime = 0.f;
    int32 PlaybackId = INDEX_NONE;
    int32 WindowCount = 0;
};

UCLASS(meta=(DisplayName="CT Block Input Held"))
class COMBATTOOLSET_API UCTCondition_BlockHeld : public UGAECondition
{
    GENERATED_BODY()

public:
    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};

UCLASS(meta=(DisplayName="CT Resume Block"))
class COMBATTOOLSET_API UCTCondition_ResumeBlock : public UGAECondition
{
    GENERATED_BODY()

public:
    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override;
};
