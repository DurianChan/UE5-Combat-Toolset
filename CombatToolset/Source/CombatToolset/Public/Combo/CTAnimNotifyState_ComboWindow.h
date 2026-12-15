#pragma once

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Combo/CTComboTypes.h"
#include "CTAnimNotifyState_ComboWindow.generated.h"

/** Optional timing marker only. ComboStep reads the interval before playback. */
UCLASS(meta=(DisplayName="CT Attack Windup"))
class COMBATTOOLSET_API UCTAnimNotifyState_AttackWindup : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    virtual FString GetNotifyName_Implementation() const override { return TEXT("CT Attack Windup"); }
};

UCLASS(meta=(DisplayName="CT Combo Window"))
class COMBATTOOLSET_API UCTAnimNotifyState_ComboWindow : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Combo")
    ECTComboWindow WindowType = ECTComboWindow::Combo;

    virtual FString GetNotifyName_Implementation() const override;
    virtual void NotifyBegin(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, float Duration,
        const FAnimNotifyEventReference& Reference) override;
    virtual void NotifyEnd(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& Reference) override;
    virtual void BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload) override;
    virtual void BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload) override;

private:
    void SendWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback, bool bBegin) const;
};
