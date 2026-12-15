#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "GameplayTagContainer.h"
#include "GAEAnimNotify_GameplayEvent.generated.h"

UCLASS(meta=(DisplayName="GAE Send Gameplay Event"))
class GAMEPLAYABILITYEXTENSION_API UGAEAnimNotify_GameplayEvent : public UAnimNotify
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Gameplay Event")
    FGameplayTag EventTag;
    UPROPERTY(EditAnywhere, Category="Gameplay Event")
    float Magnitude = 0.f;

    virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& EventReference) override;
};

UCLASS(meta=(DisplayName="GAE Gameplay Event Window"))
class GAMEPLAYABILITYEXTENSION_API UGAEAnimNotifyState_GameplayEvent : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Gameplay Event")
    FGameplayTag BeginTag;
    UPROPERTY(EditAnywhere, Category="Gameplay Event")
    FGameplayTag EndTag;

    virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration,
        const FAnimNotifyEventReference& EventReference) override;
    virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& EventReference) override;
};
