#include "Animation/CTAnimNode_WeaponPoseOverlay.h"
#include "Animation/CTCombatAnimSet.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "Equipment/CTEquipmentComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

void FAnimNode_CTWeaponPoseOverlay::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
    Source.Initialize(Context);
    Current = {};
    Previous = {};
    CurrentWeight = PreviousWeight = TargetWeight = 0.f;
}

void FAnimNode_CTWeaponPoseOverlay::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
    Source.CacheBones(Context);
    Current.CompactWeights.Reset();
    Previous.CompactWeights.Reset();
}

void FAnimNode_CTWeaponPoseOverlay::PreUpdate(const UAnimInstance* AnimInstance)
{
    const AActor* Owner = AnimInstance->GetOwningActor();
    if (Owner && (!Equipment.IsValid() || Equipment->GetOwner() != Owner))
    {
        Equipment = Owner->FindComponentByClass<UCTEquipmentComponent>();
    }
    const FCTWeaponPoseFragment* Pose = Owner && Equipment.IsValid() ? Equipment->GetHeldWeaponPose() : nullptr;
    UAnimSequence* Sequence = Pose ? UCTCombatAnimSet::ForActor<UAnimSequence>(Owner, Pose->UpperBodyPoseTag) : nullptr;
    TargetWeight = 0.f;
    if (!Sequence)
    {
        return;
    }

    if (Current.Sequence != Sequence || Current.BoneWeights != Pose->BoneWeights)
    {
        Previous = MoveTemp(Current);
        PreviousWeight = CurrentWeight;
        Current = {};
        CurrentWeight = 0.f;
        Current.Sequence = Sequence;
        Current.BoneWeights = Pose->BoneWeights;
    }
    Current.BlendIn = Pose->BlendInTime;
    Current.BlendOut = Pose->BlendOutTime;
    Current.bFreeze = Pose->bFreezeAtFirstFrame;

    const ACharacter* Character = Cast<ACharacter>(Owner);
    const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    const FRichCurve* Curve = Pose->WeightBySpeed.GetRichCurveConst();
    const float Speed = Movement ? Movement->Velocity.Size2D() : Owner->GetVelocity().Size2D();
    const float SpeedWeight = Curve->IsEmpty() ? 1.f : Curve->Eval(Speed);
    TargetWeight = FMath::Clamp(SpeedWeight * (Movement && Movement->IsFalling() ? Pose->InAirWeight : 1.f), 0.f, 1.f);
}

void FAnimNode_CTWeaponPoseOverlay::Update_AnyThread(const FAnimationUpdateContext& Context)
{
    Source.Update(Context);
    const float Delta = Context.GetDeltaTime();
    const float Duration = TargetWeight > CurrentWeight ? Current.BlendIn : Current.BlendOut;
    CurrentWeight = Duration > 0.f ? FMath::FInterpConstantTo(CurrentWeight, TargetWeight, Delta, 1.f / Duration) : TargetWeight;
    PreviousWeight = Current.BlendIn > 0.f ? FMath::Max(0.f, PreviousWeight - Delta / Current.BlendIn) : 0.f;
    if (PreviousWeight <= 0.f)
    {
        Previous = {};
    }
    for (FCTWeaponPoseSample* Sample : {&Current, &Previous})
    {
        if (Sample->Sequence)
        {
            const float Length = Sample->Sequence->GetPlayLength();
            Sample->Time = Sample->bFreeze || Length <= 0.f ? 0.f : FMath::Fmod(Sample->Time + Delta, Length);
        }
    }
}

void FAnimNode_CTWeaponPoseOverlay::BuildWeights(const FBoneContainer& Bones, const TArray<FCTPoseBoneWeight>& Entries, TArray<float>& Weights)
{
    Weights.Init(0.f, Bones.GetCompactPoseNumBones());
    for (const FCTPoseBoneWeight& Entry : Entries)
    {
        const int32 BoneIndex = Bones.GetPoseBoneIndexForBoneName(Entry.Bone);
        if (BoneIndex == INDEX_NONE)
        {
            continue;
        }
        const FCompactPoseBoneIndex Parent = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIndex));
        if (Parent.GetInt() == INDEX_NONE)
        {
            continue;
        }
        for (int32 Index = 1; Index < Weights.Num(); ++Index)
        {
            const FCompactPoseBoneIndex Bone(Index);
            if (Bone == Parent || (Entry.bIncludeChildren && Bones.BoneIsChildOf(Bone, Parent)))
            {
                Weights[Index] = FMath::Clamp(Entry.Weight, 0.f, 1.f);
            }
        }
    }
}

void FAnimNode_CTWeaponPoseOverlay::Evaluate_AnyThread(FPoseContext& Output)
{
    Source.Evaluate(Output);
    if (CurrentWeight <= 0.f && PreviousWeight <= 0.f)
    {
        return;
    }

    FPoseContext CurrentPose(Output);
    FPoseContext PreviousPose(Output);
    const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
    const auto Sample = [&Bones](FCTWeaponPoseSample& Data, float Weight, FPoseContext& Pose)
    {
        if (!Data.Sequence || Weight <= 0.f)
        {
            return false;
        }
        if (Data.CompactWeights.IsEmpty())
        {
            BuildWeights(Bones, Data.BoneWeights, Data.CompactWeights);
        }
        FAnimationPoseData PoseData(Pose);
        Data.Sequence->GetAnimationPose(PoseData, FAnimExtractContext(static_cast<double>(Data.Time)));
        return true;
    };
    const bool bCurrent = Sample(Current, CurrentWeight, CurrentPose);
    const bool bPrevious = Sample(Previous, PreviousWeight, PreviousPose);
    for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
    {
        const int32 Index = Bone.GetInt();
        const float Alpha = bCurrent ? CurrentWeight * Current.CompactWeights[Index] : 0.f;
        const float OldAlpha = bPrevious ? FMath::Min(PreviousWeight * Previous.CompactWeights[Index], 1.f - Alpha) : 0.f;
        const auto Blend = [&](const FTransform& Target, float Weight)
        {
            FTransform& SourceBone = Output.Pose[Bone];
            SourceBone.SetTranslation(FMath::Lerp(SourceBone.GetTranslation(), Target.GetTranslation(), Weight));
            SourceBone.SetRotation(FQuat::Slerp(SourceBone.GetRotation(), Target.GetRotation(), Weight));
        };
        if (OldAlpha > 0.f)
        {
            Blend(PreviousPose.Pose[Bone], OldAlpha / (1.f - Alpha));
        }
        if (Alpha > 0.f)
        {
            Blend(CurrentPose.Pose[Bone], Alpha);
        }
    }
}
