#pragma once

#include "Ability/GAEGameplayAbility.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/GameModeBase.h"
#include "GAENetworkAutomationTypes.generated.h"

UCLASS(HideDropdown, NotBlueprintable)
class UGAENetworkRejectCondition : public UGAECondition
{
    GENERATED_BODY()
public:
    virtual bool Evaluate_Implementation(const FGAEExecutionContext& Context) const override
    {
        return Context.GetActorInfo() && !Context.GetActorInfo()->IsNetAuthority();
    }
};

UCLASS(HideDropdown, NotBlueprintable)
class UGAENetworkAutomationAbility : public UGAEGameplayAbility
{
    GENERATED_BODY()
public:
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData) override;

    TArray<int32> SentPredictions;
    TArray<int32> Corrections;

protected:
    virtual void OnPredictedTransitionSent(int32 TransitionIndex, int32 Sequence) override
    {
        SentPredictions.Add(Sequence);
    }
    virtual void OnStateCorrected(int32 AcknowledgedSequence) override
    {
        Corrections.Add(AcknowledgedSequence);
    }
};

UCLASS(HideDropdown, NotBlueprintable)
class AGAENetworkAutomationPawn : public ADefaultPawn, public IAbilitySystemInterface
{
    GENERATED_BODY()
public:
    AGAENetworkAutomationPawn();
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
    virtual void PossessedBy(AController* NewController) override;
    virtual void OnRep_Controller() override;

private:
    UPROPERTY()
    TObjectPtr<UAbilitySystemComponent> ASC;
};

UCLASS(HideDropdown, NotBlueprintable)
class AGAENetworkAutomationMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AGAENetworkAutomationMode();
};
