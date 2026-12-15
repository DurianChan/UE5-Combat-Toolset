#include "Notifies/GAEAnimNotify_GameplayEvent.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"

namespace
{
void SendEvent(USkeletalMeshComponent* Mesh, FGameplayTag Tag, float Magnitude)
{
    if (!Tag.IsValid() || !IsValid(Mesh) || !Mesh->GetWorld() || !Mesh->GetWorld()->IsGameWorld())
    {
        return;
    }
    if (AActor* Actor = Mesh->GetOwner(); IsValid(Actor) && UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor))
    {
        FGameplayEventData Event;
        Event.EventTag = Tag;
        Event.Instigator = Actor;
        Event.Target = Actor;
        Event.EventMagnitude = Magnitude;
        UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Actor, Tag, Event);
    }
}
}

void UGAEAnimNotify_GameplayEvent::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    Super::Notify(MeshComp, Animation, EventReference);
    SendEvent(MeshComp, EventTag, Magnitude);
}

void UGAEAnimNotifyState_GameplayEvent::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
    SendEvent(MeshComp, BeginTag, TotalDuration);
}

void UGAEAnimNotifyState_GameplayEvent::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    Super::NotifyEnd(MeshComp, Animation, EventReference);
    SendEvent(MeshComp, EndTag, 0.f);
}
