#pragma once

#include "Ability/GAEGameplayAbility.h"
#include "GameplayEffect.h"
#include "GAEAutomationTypes.generated.h"

UCLASS(HideDropdown, NotBlueprintable, meta=(GAEHidden))
class UGAEAutomationAction : public UGAEAction
{
    GENERATED_BODY()
public:
    virtual void OnEvent_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;
    virtual void OnTick_Implementation(const FGAEExecutionContext& Context, float DeltaSeconds) override;
};

UCLASS(HideDropdown, NotBlueprintable)
class UGAEAutomationCondition : public UGAECondition
{
    GENERATED_BODY()
public:
    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override
    {
        ++Evaluations;
        return bResult;
    }

    bool bResult = false;
    mutable int32 Evaluations = 0;
};

UCLASS(HideDropdown, NotBlueprintable)
class UGAEAutomationEffect : public UGameplayEffect
{
    GENERATED_BODY()
public:
    UGAEAutomationEffect();
};

UCLASS()
class UGAEAutomationAttributes : public UAttributeSet
{
    GENERATED_BODY()
public:
    UPROPERTY()
    FGameplayAttributeData Value{100.f};
    UPROPERTY()
    FGameplayAttributeData Other{100.f};

    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UGAEAutomationAttributes, Value)
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UGAEAutomationAttributes, Other)
};

UCLASS(HideDropdown, NotBlueprintable)
class UGAEAutomationTargetEffect : public UGameplayEffect
{
    GENERATED_BODY()
public:
    UGAEAutomationTargetEffect();
};

UCLASS(HideDropdown, NotBlueprintable)
class UGAEAutomationAbility : public UGAEGameplayAbility
{
    GENERATED_BODY()
public:
    enum class EScenario { Priority, Loop, Cleanup, Message, Timer, Tick, GlobalTimer };
    int32 ExitCalls = 0;
    int32 TickCalls = 0;
    EGAEExitReason LastExit = EGAEExitReason::Transition;
    double ReceivedAmount = 0;
};
