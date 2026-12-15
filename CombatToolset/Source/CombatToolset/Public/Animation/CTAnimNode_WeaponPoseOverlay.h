#pragma once

#include "Animation/AnimNodeBase.h"
#include "Equipment/CTEquipmentTypes.h"
#include "CTAnimNode_WeaponPoseOverlay.generated.h"

class UCTEquipmentComponent;

USTRUCT()
struct FCTWeaponPoseSample
{
    GENERATED_BODY()

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> Sequence;

    TArray<FCTPoseBoneWeight> BoneWeights;
    TArray<float> CompactWeights;
    float Time = 0.f;
    float BlendIn = .2f;
    float BlendOut = .2f;
    bool bFreeze = false;
};

USTRUCT(BlueprintInternalUseOnly)
struct COMBATTOOLSET_API FAnimNode_CTWeaponPoseOverlay : public FAnimNode_Base
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category=Links)
    FPoseLink Source;

    virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
    virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
    virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
    virtual void Evaluate_AnyThread(FPoseContext& Output) override;
    virtual bool HasPreUpdate() const override { return true; }
    virtual void PreUpdate(const UAnimInstance* AnimInstance) override;

    static void BuildWeights(const FBoneContainer& Bones, const TArray<FCTPoseBoneWeight>& Entries, TArray<float>& Weights);

private:
    UPROPERTY(Transient)
    FCTWeaponPoseSample Current;

    UPROPERTY(Transient)
    FCTWeaponPoseSample Previous;

    TWeakObjectPtr<UCTEquipmentComponent> Equipment;
    float CurrentWeight = 0.f;
    float PreviousWeight = 0.f;
    float TargetWeight = 0.f;
};
