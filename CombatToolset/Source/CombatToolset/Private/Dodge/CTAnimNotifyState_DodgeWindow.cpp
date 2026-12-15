#include "Dodge/CTAnimNotifyState_DodgeWindow.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dodge/CTGA_Dodge.h"
#include "Equipment/CTEquipmentComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"

FString UCTAnimNotifyState_DodgeWindow::GetNotifyName_Implementation() const
{
    return FString::Printf(TEXT("Dodge: %s"), *UEnum::GetDisplayValueAsText(Window).ToString());
}

void UCTAnimNotifyState_DodgeWindow::NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float,
    const FAnimNotifyEventReference& Reference)
{
    const auto* Playback = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    SendWindow(Mesh, Animation, Playback ? Playback->MontageInstanceID : INDEX_NONE, true);
}

void UCTAnimNotifyState_DodgeWindow::NotifyEnd(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& Reference)
{
    const auto* Playback = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    SendWindow(Mesh, Animation, Playback ? Playback->MontageInstanceID : INDEX_NONE, false);
}

void UCTAnimNotifyState_DodgeWindow::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    SendWindow(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID, true);
}

void UCTAnimNotifyState_DodgeWindow::BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload)
{
    SendWindow(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID, false);
}

void UCTAnimNotifyState_DodgeWindow::SendWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    int32 Playback, bool bBegin) const
{
    AActor* Owner = Mesh ? Mesh->GetOwner() : nullptr;
    if (!Owner || !Owner->GetWorld()->IsGameWorld() || Owner->GetLocalRole() == ROLE_SimulatedProxy || Playback == INDEX_NONE)
    {
        return;
    }
    const auto* Equipment = UCTEquipmentComponent::FindEquipment(Owner);
    UAbilitySystemComponent* ASC = Equipment ? Equipment->GetAbilitySystem() : nullptr;
    if (!ASC)
    {
        ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner);
    }
    if (!ASC)
    {
        if (const auto* Pawn = Cast<APawn>(Owner))
        {
            ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn->GetPlayerState());
        }
    }
    if (auto* Dodge = ASC ? Cast<UCTGA_Dodge>(ASC->GetAnimatingAbility()) : nullptr)
    {
        Dodge->UpdateWindow(Animation, Playback, Window, bBegin);
    }
}
