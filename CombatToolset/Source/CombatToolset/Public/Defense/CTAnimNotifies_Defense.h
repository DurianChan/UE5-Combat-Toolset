#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Defense/CTDefenseTypes.h"
#include "CTAnimNotifies_Defense.generated.h"

UCLASS(meta=(DisplayName="CT Defense Window"))
class COMBATTOOLSET_API UCTAnimNotifyState_DefenseWindow : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    UCTAnimNotifyState_DefenseWindow();

    UPROPERTY(EditAnywhere, Category="Defense")
    ECTDefenseWindow Window = ECTDefenseWindow::PerfectBlock;

    virtual void BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload) override;
    virtual void BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload) override;

private:
    void UpdateWindow(const FBranchingPointNotifyPayload& Payload, bool bBegin) const;
};

UCLASS(meta=(DisplayName="CT Counter Damage"))
class COMBATTOOLSET_API UCTAnimNotify_CounterDamage : public UAnimNotify
{
    GENERATED_BODY()
public:
    UCTAnimNotify_CounterDamage();
    virtual void BranchingPointNotify(FBranchingPointNotifyPayload& Payload) override;
};
