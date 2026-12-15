#pragma once

#include "Abilities/Tasks/AbilityTask.h"
#include "GAEAbilityTask_StateMachineTick.generated.h"

UCLASS()
class UGAEAbilityTask_StateMachineTick : public UAbilityTask
{
    GENERATED_BODY()
public:
    UGAEAbilityTask_StateMachineTick() { bTickingTask = true; }
    virtual void TickTask(float DeltaTime) override;
};
