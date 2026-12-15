#pragma once

#include "Actions/GAEAction.h"
#include "Transitions/GAETransitionTrigger.h"
#include "GAEStateMachineDefinition.generated.h"

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEStateDef
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="State")
    FName Name;

    UPROPERTY(VisibleAnywhere, Category="State")
    FGuid Id;

    UPROPERTY(Instanced)
    TArray<TObjectPtr<UGAEAction>> Actions;

    UPROPERTY(EditAnywhere, Category="State")
    EGAECompletionPolicy Completion = EGAECompletionPolicy::Never;

    UPROPERTY(EditAnywhere, Category="State")
    FGAEConditionExpression EnterConditions;

    UPROPERTY()
    EGAEResult ExitResult = EGAEResult::Any;
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAETransitionDef
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, Category="Transition")
    FGuid Id;

    UPROPERTY()
    int32 From = INDEX_NONE;

    UPROPERTY()
    int32 To = INDEX_NONE;

    UPROPERTY(EditAnywhere, Instanced, Category="Transition")
    TArray<TObjectPtr<UGAETransitionTrigger>> Triggers;

    UPROPERTY(EditAnywhere, Category="Transition")
    FGAEConditionExpression Conditions;

    UPROPERTY(EditAnywhere, Category="Transition")
    int32 Priority = 0;

    UPROPERTY(EditAnywhere, Category="Transition")
    bool bTick = false;

    UPROPERTY(EditAnywhere, Category="Transition")
    EGAETransitionNetMode NetMode = EGAETransitionNetMode::Local;

    UPROPERTY(EditAnywhere, Category="Transition", meta=(EditCondition="NetMode == EGAETransitionNetMode::ClientPredicted", EditConditionHides))
    bool bServerValidate = true;
};

UCLASS()
class GAMEPLAYABILITYEXTENSION_API UGAEStateMachineDefinition : public UObject
{
    GENERATED_BODY()
public:
    UPROPERTY()
    TArray<FGAEStateDef> States;

    UPROPERTY()
    TArray<FGAETransitionDef> Transitions;

    UPROPERTY()
    int32 Entry = INDEX_NONE;

    UPROPERTY()
    TArray<int32> AnyStateTransitions;

    void BuildTransitionIndex();
    void GetOutgoing(int32 State, TArray<int32>& OutTransitions) const;
};

class GAMEPLAYABILITYEXTENSION_API FGAEStateMachineBuilder
{
public:
    explicit FGAEStateMachineBuilder(UObject* Outer);

    int32 AddState(FName Name, EGAECompletionPolicy Completion = EGAECompletionPolicy::Never);
    int32 AddExit(FName Name, EGAEResult Result = EGAEResult::Succeeded);
    int32 AddTransition(int32 From, int32 To, int32 Priority = 0);
    void SetEntry(int32 State);

    FGAEStateDef& State(int32 Index) { return Definition->States[Index]; }
    FGAETransitionDef& Transition(int32 Index) { return Definition->Transitions[Index]; }

    template<typename T>
    T* AddAction(int32 StateIndex)
    {
        T* Action = NewObject<T>(Definition.Get());
        Action->Id = FGuid::NewGuid();
        State(StateIndex).Actions.Add(Action);
        return Action;
    }

    template<typename T>
    T* AddTrigger(int32 TransitionIndex)
    {
        T* Trigger = NewObject<T>(Definition.Get());
        Transition(TransitionIndex).Triggers.Add(Trigger);
        return Trigger;
    }

    UGAEStateMachineDefinition* Build();

private:
    TStrongObjectPtr<UGAEStateMachineDefinition> Definition;
};
