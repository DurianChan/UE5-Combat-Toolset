#pragma once

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Templates/SubclassOf.h"
#include "CTAnimNotifies_HitReact.generated.h"

class UGameplayEffect;

UCLASS(meta=(DisplayName="CT HitReact Window"))
class COMBATTOOLSET_API UCTAnimNotifyState_HitReactWindow : public UAnimNotifyState
{
    GENERATED_BODY()

public:
    virtual FString GetNotifyName_Implementation() const override { return TEXT("CT HitReact Window (Cancelable)"); }
    virtual void NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float Duration,
        const FAnimNotifyEventReference& Reference) override;
    virtual void BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload) override;
};

UCLASS(meta=(DisplayName="CT Armor Window"))
class COMBATTOOLSET_API UCTAnimNotifyState_ArmorWindow : public UAnimNotifyState
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Armor")
    TSubclassOf<UGameplayEffect> ArmorEffect;

    virtual void NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float Duration,
        const FAnimNotifyEventReference& Reference) override;
    virtual void NotifyEnd(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& Reference) override;
    virtual void BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload) override;
    virtual void BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload) override;

private:
    void Forward(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback, bool bBegin) const;
};
