#pragma once

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Dodge/CTDodgeTypes.h"
#include "CTAnimNotifyState_DodgeWindow.generated.h"

UCLASS(meta=(DisplayName="CT Dodge Window"))
class COMBATTOOLSET_API UCTAnimNotifyState_DodgeWindow : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Dodge")
    ECTDodgeWindow Window = ECTDodgeWindow::Invulnerable;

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
