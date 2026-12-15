#include "Combo/CTAnimNotifyState_ComboWindow.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Components/SkeletalMeshComponent.h"
#include "Equipment/CTEquipmentComponent.h"

FString UCTAnimNotifyState_ComboWindow::GetNotifyName_Implementation() const
{
    return FString::Printf(TEXT("Combo: %s"), *UEnum::GetDisplayValueAsText(WindowType).ToString());
}

void UCTAnimNotifyState_ComboWindow::NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float,
    const FAnimNotifyEventReference& Reference)
{
    const auto* Playback = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    SendWindow(Mesh, Animation, Playback ? Playback->MontageInstanceID : INDEX_NONE, true);
}

void UCTAnimNotifyState_ComboWindow::NotifyEnd(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& Reference)
{
    const auto* Playback = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    SendWindow(Mesh, Animation, Playback ? Playback->MontageInstanceID : INDEX_NONE, false);
}

void UCTAnimNotifyState_ComboWindow::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    SendWindow(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID, true);
}

void UCTAnimNotifyState_ComboWindow::BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload)
{
    SendWindow(Payload.SkelMeshComponent, Payload.SequenceAsset, Payload.MontageInstanceID, false);
}

void UCTAnimNotifyState_ComboWindow::SendWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    int32 Playback, bool bBegin) const
{
    AActor* Owner = Mesh ? Mesh->GetOwner() : nullptr;
    const FGameplayTag Tag = CTComboWindowEvent(WindowType, bBegin);
    if (Owner && Owner->GetWorld() && Owner->GetWorld()->IsGameWorld() && Tag.IsValid() &&
        Owner->GetLocalRole() != ROLE_SimulatedProxy)
    {
        FGameplayEventData Data;
        Data.EventTag = Tag;
        Data.Instigator = Owner;
        Data.Target = Owner;
        Data.OptionalObject = Animation;
        Data.EventMagnitude = static_cast<float>(Playback);
        const UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Owner);
        UAbilitySystemComponent* ASC = Equipment ? Equipment->GetAbilitySystem() : nullptr;
        if (!ASC)
        {
            ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Owner);
        }
        if (ASC)
        {
            ASC->HandleGameplayEvent(Tag, &Data);
        }
    }
}
