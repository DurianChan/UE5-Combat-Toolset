#include "Core/GAEStateMachineDefinition.h"

void UGAEStateMachineDefinition::BuildTransitionIndex()
{
    AnyStateTransitions.Reset();
    for (int32 Index = 0; Index < Transitions.Num(); ++Index)
    {
        if (Transitions[Index].From == INDEX_NONE)
        {
            AnyStateTransitions.Add(Index);
        }
    }
}

void UGAEStateMachineDefinition::GetOutgoing(int32 State, TArray<int32>& OutTransitions) const
{
    OutTransitions = AnyStateTransitions;
    for (int32 Index = 0; Index < Transitions.Num(); ++Index)
    {
        if (Transitions[Index].From == State)
        {
            OutTransitions.Add(Index);
        }
    }
    OutTransitions.Sort([this](int32 A, int32 B)
    {
        const int32 PriorityA = Transitions[A].Priority;
        const int32 PriorityB = Transitions[B].Priority;
        return PriorityA == PriorityB ? A < B : PriorityA > PriorityB;
    });
}

FGAEStateMachineBuilder::FGAEStateMachineBuilder(UObject* Outer)
    : Definition(NewObject<UGAEStateMachineDefinition>(Outer))
{
}

int32 FGAEStateMachineBuilder::AddState(FName Name, EGAECompletionPolicy Completion)
{
    FGAEStateDef State;
    State.Name = Name;
    State.Id = FGuid::NewGuid();
    State.Completion = Completion;
    return Definition->States.Add(MoveTemp(State));
}

int32 FGAEStateMachineBuilder::AddExit(FName Name, EGAEResult Result)
{
    const int32 Index = AddState(Name);
    State(Index).ExitResult = Result == EGAEResult::Any ? EGAEResult::Succeeded : Result;
    return Index;
}

int32 FGAEStateMachineBuilder::AddTransition(int32 From, int32 To, int32 Priority)
{
    FGAETransitionDef Transition;
    Transition.From = From;
    Transition.To = To;
    Transition.Priority = Priority;
    Transition.Id = FGuid::NewGuid();
    return Definition->Transitions.Add(MoveTemp(Transition));
}

void FGAEStateMachineBuilder::SetEntry(int32 StateIndex)
{
    Definition->Entry = StateIndex;
}

UGAEStateMachineDefinition* FGAEStateMachineBuilder::Build()
{
    Definition->BuildTransitionIndex();
    return Definition.Get();
}
