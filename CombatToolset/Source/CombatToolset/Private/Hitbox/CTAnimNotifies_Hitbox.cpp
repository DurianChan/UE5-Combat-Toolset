#include "Hitbox/CTAnimNotifies_Hitbox.h"

#include "Animation/ActiveMontageInstanceScope.h"
#include "Components/SkeletalMeshComponent.h"
#include "Hitbox/CTHitboxComponent.h"

namespace
{
int32 PlaybackOf(const FAnimNotifyEventReference& Reference)
{
    const auto* Playback = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    return Playback ? Playback->MontageInstanceID : INDEX_NONE;
}

UCTHitboxComponent* FindHitbox(const USkeletalMeshComponent* Mesh)
{
    const AActor* Owner = Mesh ? Mesh->GetOwner() : nullptr;
    return Owner ? Owner->FindComponentByClass<UCTHitboxComponent>() : nullptr;
}
}

void UCTAnimNotifyState_HitWindow::Forward(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback, bool bBegin) const
{
    if (auto* Hitbox = FindHitbox(Mesh))
    {
        Hitbox->NotifyWindow(Mesh, Animation, Playback, this, HitboxTags, Policy, HitIndex, bBegin);
    }
}

void UCTAnimNotifyState_HitWindow::NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float,
    const FAnimNotifyEventReference& Reference)
{
    Forward(Mesh, Animation, PlaybackOf(Reference), true);
}

void UCTAnimNotifyState_HitWindow::NotifyEnd(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& Reference)
{
    Forward(Mesh, Animation, PlaybackOf(Reference), false);
}

void UCTAnimNotifyState_HitWindow::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    Forward(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID, true);
}

void UCTAnimNotifyState_HitWindow::BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload)
{
    Forward(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID, false);
}

void UCTAnimNotify_AreaHit::Forward(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback) const
{
    if (auto* Hitbox = FindHitbox(Mesh))
    {
        Hitbox->NotifyAreaHit(Mesh, Animation, Playback, Area, HitIndex);
    }
}

void UCTAnimNotify_AreaHit::Notify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& Reference)
{
    Forward(Mesh, Animation, PlaybackOf(Reference));
}

void UCTAnimNotify_AreaHit::BranchingPointNotify(FBranchingPointNotifyPayload& Payload)
{
    Forward(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID);
}
