#pragma once

#include "Actions/GAEBuiltinActions.h"
#include "CTAction_PlayDodge.generated.h"

UCLASS(meta=(DisplayName="Play Dodge"))
class COMBATTOOLSET_API UCTAction_PlayDodge : public UGAEAction_PlayMontage
{
    GENERATED_BODY()
public:
    UCTAction_PlayDodge();

    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;
};
