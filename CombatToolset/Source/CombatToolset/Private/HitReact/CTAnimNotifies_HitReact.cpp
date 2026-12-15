#include "HitReact/CTAnimNotifies_HitReact.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Hitbox/CTHitLibrary.h"
#include "HitReact/CTGA_HitReact.h"

namespace
{
int32 GetPlayback(const FAnimNotifyEventReference& Reference)
{
    const auto* Data = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    return Data ? Data->MontageInstanceID : INDEX_NONE;
}

UCTAbilitySystemComponent* FindASC(USkeletalMeshComponent* Mesh)
{
    return Mesh ? Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Mesh->GetOwner())) : nullptr;
}

void OpenCancel(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback)
{
    auto* ASC = FindASC(Mesh);
    if (auto* Ability = ASC ? Cast<UCTGA_HitReact>(ASC->GetAnimatingAbility()) : nullptr)
    {
        Ability->OpenCancelWindow(Animation, Playback);
    }
}
}

void UCTAnimNotifyState_HitReactWindow::NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float,
    const FAnimNotifyEventReference& Reference)
{
    OpenCancel(Mesh, Animation, GetPlayback(Reference));
}

void UCTAnimNotifyState_HitReactWindow::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    OpenCancel(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID);
}

void UCTAnimNotifyState_ArmorWindow::NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float,
    const FAnimNotifyEventReference& Reference)
{
    Forward(Mesh, Animation, GetPlayback(Reference), true);
}

void UCTAnimNotifyState_ArmorWindow::NotifyEnd(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& Reference)
{
    Forward(Mesh, Animation, GetPlayback(Reference), false);
}

void UCTAnimNotifyState_ArmorWindow::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    Forward(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID, true);
}

void UCTAnimNotifyState_ArmorWindow::BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload)
{
    Forward(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID, false);
}

void UCTAnimNotifyState_ArmorWindow::Forward(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback, bool bBegin) const
{
    if (auto* ASC = FindASC(Mesh); ASC && Playback != INDEX_NONE)
    {
        ASC->UpdateArmorWindow(this, Animation, Playback, ArmorEffect, bBegin);
    }
}
