#pragma once

#include "ActiveGameplayEffectHandle.h"
#include "GameplayEffectTypes.h"
#include "Core/GAECondition.h"
#include "GAEAction.generated.h"

class UGameplayEffect;
class UAbilityTask;
class FDataValidationContext;

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class GAMEPLAYABILITYEXTENSION_API UGAEAction : public UObject
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Action")
    FText DisplayName;

    UPROPERTY(EditAnywhere, Category="Action", meta=(MultiLine))
    FString Comment;

    UPROPERTY(EditAnywhere, Category="Action")
    bool bEnabled = true;

    UPROPERTY(EditAnywhere, Category="Action")
    bool bTick = false;

    UPROPERTY(EditAnywhere, Category="Network")
    bool bRunOnServer = true;

    UPROPERTY(EditAnywhere, Category="Network")
    bool bRunOnClient = true;

    UPROPERTY(VisibleAnywhere, Category="Action")
    FGuid Id;

    UPROPERTY(EditAnywhere, Category="Action")
    TArray<FGAEEventInterest> Events;

    UPROPERTY(EditAnywhere, Category="Action")
    FGAEConditionExpression ExecutionConditions;

    UFUNCTION(BlueprintNativeEvent, Category="State Machine")
    void OnEnter(const FGAEExecutionContext& Context);
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) {}

    UFUNCTION(BlueprintNativeEvent, Category="State Machine")
    void OnEvent(const FGAEExecutionContext& Context);
    virtual void OnEvent_Implementation(const FGAEExecutionContext& Context) {}

    UFUNCTION(BlueprintNativeEvent, Category="State Machine")
    void OnTick(const FGAEExecutionContext& Context, float DeltaSeconds);
    virtual void OnTick_Implementation(const FGAEExecutionContext& Context, float DeltaSeconds) {}

    UFUNCTION(BlueprintNativeEvent, Category="State Machine")
    void OnExit(const FGAEExecutionContext& Context, EGAEExitReason Reason);
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) {}

    UFUNCTION(BlueprintCallable, Category="State Machine")
    void FinishAction(EGAEResult Result = EGAEResult::Succeeded);

    UFUNCTION(BlueprintCallable, Category="State Machine")
    void PostEvent(const FGAEEvent& Event);

    UFUNCTION(BlueprintCallable, Category="State Machine")
    void TrackTask(UAbilityTask* Task);

    UFUNCTION(BlueprintCallable, Category="State Machine")
    FActiveGameplayEffectHandle ApplyEffectScoped(TSubclassOf<UGameplayEffect> Effect, float Level = 1.0f);

    UFUNCTION(BlueprintCallable, Category="State Machine")
    void AddTagsScoped(FGameplayTagContainer Tags);

    UFUNCTION(BlueprintPure, Category="State Machine")
    UObject* GetAbilityVariables() const;

    UFUNCTION(BlueprintPure, Category="State Machine")
    bool ReadNumericVariable(FName Name, double& Value) const;

    UFUNCTION(BlueprintCallable, Category="State Machine")
    bool WriteNumericVariable(FName Name, double Value);

    bool CanRun(const FGAEExecutionContext& Context) const;
    UGAEGameplayAbility* GetAbility() const;
    virtual UWorld* GetWorld() const override;

#if WITH_EDITOR
    virtual void ValidateAction(FDataValidationContext& Context) const {}
#endif

protected:
    bool IsEntered() const { return bEntered; }
    void RemoveTagScoped(FGameplayTag Tag);

private:
    friend struct FGAEStateMachineInstance;
    void Enter(const FGAEExecutionContext& Context);
    void Exit(const FGAEExecutionContext& Context, EGAEExitReason Reason);

    UPROPERTY(Transient)
    TArray<TObjectPtr<UAbilityTask>> Tasks;

    TArray<FActiveGameplayEffectHandle> Effects;
    TMap<FGameplayTag, int32> TagCounts;
    bool bEntered = false;
    uint64 EntrySerial = 0;
};
