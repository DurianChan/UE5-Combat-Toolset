#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Hitbox/CTHitboxTypes.h"
#include "CTAnimNotifies_Hitbox.generated.h"

UCLASS(meta=(DisplayName="CT Hit Window"))
class COMBATTOOLSET_API UCTAnimNotifyState_HitWindow : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(Categories="Equipment.Part,Hitbox.Body"))
    FGameplayTagContainer HitboxTags;
    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(ClampMin="0"))
    int32 HitIndex = 0;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FCTHitPolicy Policy;

    virtual void NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float Duration,
        const FAnimNotifyEventReference& Reference) override;
    virtual void NotifyEnd(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& Reference) override;
    virtual void BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload) override;
    virtual void BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload) override;
private:
    void Forward(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback, bool bBegin) const;
};

UCLASS(meta=(DisplayName="CT Area Hit"))
class COMBATTOOLSET_API UCTAnimNotify_AreaHit : public UAnimNotify
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FCTAreaQuery Area;
    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(ClampMin="0"))
    int32 HitIndex = 0;

    virtual void Notify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& Reference) override;
    virtual void BranchingPointNotify(FBranchingPointNotifyPayload& Payload) override;
private:
    void Forward(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback) const;
};
