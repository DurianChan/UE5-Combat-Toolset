#include "Compiler/GAEAbilityBlueprintCompiler.h"

#include "Ability/GAEGameplayAbility.h"
#include "Blueprint/GAEAbilityBlueprint.h"
#include "Graph/GAEStateMachineGraph.h"
#include "Misc/DataValidation.h"
#include "Transitions/GAEBuiltinTriggers.h"
#include "UObject/UObjectIterator.h"

namespace
{
void ReportValidation(const FDataValidationContext& Context, FCompilerResultsLog& Log, const UEdGraphNode* Node)
{
    for (const FDataValidationContext::FIssue& Issue : Context.GetIssues())
    {
        const FString Message = Issue.Message.ToString() + TEXT(" @@");
        if (Issue.Severity == EMessageSeverity::Error)
        {
            Log.Error(*Message, Node);
        }
        else
        {
            Log.Warning(*Message, Node);
        }
    }
}

void ValidateExpression(const FGAEConditionExpression& Expression, FCompilerResultsLog& Log, const UEdGraphNode* Node)
{
    int32 Depth = 0;
    bool bNormalized = false;
    for (int32 Index = 0; Index < Expression.Rows.Num(); ++Index)
    {
        const FGAEConditionRow& Row = Expression.Rows[Index];
        Depth = Expression.GetEffectiveIndent(Index, Depth);
        bNormalized |= Depth != Row.Indent;
        if (Row.Condition)
        {
            FDataValidationContext Context;
            static_cast<const UGAECondition*>(Row.Condition)->IsDataValid(Context);
            ReportValidation(Context, Log, Node);
        }
        else
        {
            Log.Error(TEXT("Condition row has no condition on @@."), Node);
        }
    }
    if (bNormalized)
    {
        Log.Warning(TEXT("Condition indentation will be normalized while compiling @@."), Node);
    }
}

const UGAEGraphNode_State* EntryTarget(const UGAEGraphNode_Entry& Entry)
{
    const UEdGraphPin* Output = Entry.Output();
    return Output && Output->LinkedTo.Num() == 1 ? Cast<UGAEGraphNode_State>(Output->LinkedTo[0]->GetOwningNode()) : nullptr;
}

void ValidateAction(const UGAEAction& Action, const UGAEGraphNode_State& State, FCompilerResultsLog& Log)
{
    if (!Action.bRunOnServer && !Action.bRunOnClient)
    {
        Log.Warning(TEXT("An Action on @@ has both execution sides disabled."), &State);
    }
    FDataValidationContext Context;
    Action.IsDataValid(Context);
    Action.ValidateAction(Context);
    ReportValidation(Context, Log, &State);
    ValidateExpression(Action.ExecutionConditions, Log, &State);
}

bool ValidateGraph(const UGAEStateMachineGraph& Graph, const UGAEGameplayAbility& Ability, FCompilerResultsLog& Log)
{
    const int32 StartErrors = Log.NumErrors;
    TMap<const UGAEGraphNode*, TArray<const UGAEGraphNode*>> Outgoing;
    TArray<const UGAEGraphNode_State*> States;
    TArray<const UGAEGraphNode*> Reachable;
    TArray<const UGAEGraphNode*> AnyTargets;
    TSet<FGuid> ActionIds;
    int32 Entries = 0;
    int32 AnyStates = 0;
    const EGameplayAbilityNetExecutionPolicy::Type Policy = Ability.GetNetExecutionPolicy();
    if (Ability.GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::InstancedPerActor)
    {
        Log.Error(TEXT("Gameplay Ability (State Machine) requires the Instanced Per Actor policy."));
    }
    for (UEdGraphNode* Node : Graph.Nodes)
    {
        // The Kismet compiler only clears annotations on graphs it compiles itself.
        Node->bHasCompilerMessage = false;
        Node->ErrorType = EMessageSeverity::Info;
        Node->ErrorMsg.Reset();
        if (const UGAEGraphNode_Entry* Entry = Cast<UGAEGraphNode_Entry>(Node))
        {
            ++Entries;
            if (const UGAEGraphNode_State* Initial = EntryTarget(*Entry))
            {
                Reachable.Add(Initial);
            }
            else
            {
                Log.Error(TEXT("Entry must connect to exactly one State: @@."), Entry);
            }
        }
        else if (Node->IsA<UGAEGraphNode_AnyState>())
        {
            ++AnyStates;
        }
        else if (const UGAEGraphNode_State* State = Cast<UGAEGraphNode_State>(Node))
        {
            States.Add(State);
            ValidateExpression(State->State.EnterConditions, Log, State);
            for (const UGAEAction* Action : State->State.Actions)
            {
                if (!Action || !Action->Id.IsValid() || ActionIds.Contains(Action->Id))
                {
                    Log.Error(TEXT("Empty Action or duplicate Action ID on @@."), State);
                    continue;
                }
                ActionIds.Add(Action->Id);
                ValidateAction(*Action, *State, Log);
            }
        }
        else if (const UGAEGraphNode_Transition* Edge = Cast<UGAEGraphNode_Transition>(Node))
        {
            const UGAEGraphNode* From = Edge->Source();
            const UGAEGraphNode* To = Edge->Target();
            if (!From || !To || !(From->IsA<UGAEGraphNode_State>() || From->IsA<UGAEGraphNode_AnyState>()) ||
                !(To->IsA<UGAEGraphNode_State>() || To->IsA<UGAEGraphNode_Exit>()))
            {
                Log.Error(TEXT("Transition @@ requires a valid source and destination."), Edge);
                continue;
            }
            if (From->IsA<UGAEGraphNode_AnyState>())
            {
                AnyTargets.AddUnique(To);
            }
            else
            {
                Outgoing.FindOrAdd(From).AddUnique(To);
            }

            const FGAETransitionDef& Transition = Edge->Transition;
            if (Transition.Triggers.IsEmpty() && !Transition.bTick)
            {
                Log.Error(TEXT("Transition @@ needs a Trigger or Tick."), Edge);
            }
            if ((Policy == EGameplayAbilityNetExecutionPolicy::ServerOnly && Transition.NetMode == EGAETransitionNetMode::ClientPredicted) ||
                (Policy == EGameplayAbilityNetExecutionPolicy::LocalOnly && Transition.NetMode == EGAETransitionNetMode::ServerAuthority))
            {
                Log.Error(TEXT("Ability Net Execution Policy conflicts with transition @@."), Edge);
            }
            if (Transition.NetMode != EGAETransitionNetMode::Local &&
                (Policy == EGameplayAbilityNetExecutionPolicy::LocalPredicted || Policy == EGameplayAbilityNetExecutionPolicy::ServerInitiated) &&
                Ability.GetReplicationPolicy() != EGameplayAbilityReplicationPolicy::ReplicateYes)
            {
                Log.Error(TEXT("Networked transition @@ requires the ability's replication policy to be Replicate Yes."), Edge);
            }

            ValidateExpression(Transition.Conditions, Log, Edge);
            const UGAEGraphNode_State* SourceState = Cast<UGAEGraphNode_State>(From);
            for (const UGAETransitionTrigger* Trigger : Transition.Triggers)
            {
                if (!Trigger)
                {
                    Log.Error(TEXT("Empty Trigger on @@."), Edge);
                    continue;
                }

                FDataValidationContext Context;
                Trigger->IsDataValid(Context);
                ReportValidation(Context, Log, Edge);
                if (const UGAETrigger_ActionFinished* Finished = Cast<UGAETrigger_ActionFinished>(Trigger))
                {
                    const TObjectPtr<UGAEAction>* Action = SourceState ? SourceState->State.Actions.FindByPredicate(
                        [Finished](const UGAEAction* Item) { return Item && Item->Id == Finished->ActionId; }) : nullptr;
                    if (!Action)
                    {
                        Log.Error(TEXT("On Action Finished on @@ must reference an Action on its source State."), Edge);
                    }
                    else if (Transition.NetMode == EGAETransitionNetMode::Local && (*Action)->bRunOnServer != (*Action)->bRunOnClient)
                    {
                        Log.Warning(TEXT("Local transition @@ depends on an Action that only runs on one side."), Edge);
                    }
                }
                if (Trigger->IsA<UGAETrigger_GameplayMessage>() && Transition.NetMode != EGAETransitionNetMode::Local)
                {
            Log.Note(TEXT("Gameplay Messages on @@ are delivered locally. Verify the channel is broadcast on the evaluating side."), Edge);
                }
            }
        }
    }
    if (Entries != 1)
    {
        Log.Error(TEXT("State Machine must contain exactly one Entry node."));
    }
    if (AnyStates > 1)
    {
        Log.Error(TEXT("State Machine can contain at most one Any State node."));
    }

    if (!Reachable.IsEmpty())
    {
        for (const UGAEGraphNode* Target : AnyTargets)
        {
            Reachable.AddUnique(Target);
        }
    }
    for (int32 Index = 0; Index < Reachable.Num(); ++Index)
    {
        if (const TArray<const UGAEGraphNode*>* Targets = Outgoing.Find(Reachable[Index]))
        {
            for (const UGAEGraphNode* Target : *Targets)
            {
                Reachable.AddUnique(Target);
            }
        }
    }
    for (const UGAEGraphNode_State* State : States)
    {
        if (!Reachable.Contains(State))
        {
            Log.Warning(TEXT("State @@ is unreachable."), State);
        }
        if (!Outgoing.Contains(State) && AnyTargets.IsEmpty())
        {
            Log.Warning(TEXT("State @@ has no outgoing transition."), State);
        }
    }
    return Log.NumErrors == StartErrors;
}

void CloneExpression(FGAEConditionExpression& Expression, UObject& Outer)
{
    Expression.Normalize();
    for (FGAEConditionRow& Row : Expression.Rows)
    {
        Row.Condition = Row.Condition ? DuplicateObject<UGAECondition>(Row.Condition, &Outer) : nullptr;
    }
}

UGAEStateMachineDefinition* CompileGraph(const UGAEStateMachineGraph& Graph, UGAEGameplayAbility& Ability)
{
    // A definition with its parent's subobject name would inherit a private archetype across packages.
    const FGuid ClassId = FGuid::NewDeterministicGuid(Ability.GetClass()->GetPathName());
    const FName BaseName(FString::Printf(TEXT("CompiledStateMachine_%s"), *ClassId.ToString(EGuidFormats::Digits)));
    const FName DefinitionName = MakeUniqueObjectName(&Ability, UGAEStateMachineDefinition::StaticClass(), BaseName);
    UGAEStateMachineDefinition* Definition = NewObject<UGAEStateMachineDefinition>(&Ability, DefinitionName);
    TMap<const UGAEGraphNode*, int32> Indices;
    const UGAEGraphNode_State* Initial = nullptr;

    for (const UEdGraphNode* Node : Graph.Nodes)
    {
        if (const UGAEGraphNode_State* State = Cast<UGAEGraphNode_State>(Node))
        {
            FGAEStateDef Copy = State->State;
            CloneExpression(Copy.EnterConditions, *Definition);
            for (TObjectPtr<UGAEAction>& Action : Copy.Actions)
            {
                Action = DuplicateObject<UGAEAction>(Action, Definition);
                Action->ExecutionConditions.Normalize();
            }
            Indices.Add(State, Definition->States.Add(MoveTemp(Copy)));
        }
        else if (const UGAEGraphNode_Exit* Exit = Cast<UGAEGraphNode_Exit>(Node))
        {
            FGAEStateDef StateDefinition;
            StateDefinition.Name = Exit->ExitName;
            StateDefinition.Id = Exit->NodeGuid;
            StateDefinition.ExitResult = Exit->bSucceeded ? EGAEResult::Succeeded : EGAEResult::Failed;
            Indices.Add(Exit, Definition->States.Add(MoveTemp(StateDefinition)));
        }
        else if (const UGAEGraphNode_Entry* Entry = Cast<UGAEGraphNode_Entry>(Node))
        {
            Initial = EntryTarget(*Entry);
        }
    }

    for (const UEdGraphNode* Node : Graph.Nodes)
    {
        if (const UGAEGraphNode_Transition* Edge = Cast<UGAEGraphNode_Transition>(Node))
        {
            FGAETransitionDef Copy = Edge->Transition;
            const int32* Source = Indices.Find(Edge->Source());
            Copy.From = Source ? *Source : INDEX_NONE;
            Copy.To = Indices.FindChecked(Edge->Target());
            CloneExpression(Copy.Conditions, *Definition);
            for (TObjectPtr<UGAETransitionTrigger>& Trigger : Copy.Triggers)
            {
                Trigger = DuplicateObject<UGAETransitionTrigger>(Trigger, Definition);
            }
            Definition->Transitions.Add(MoveTemp(Copy));
        }
    }
    Definition->Entry = Indices.FindChecked(Initial);
    Definition->BuildTransitionIndex();
    return Definition;
}
}

void FGAEAbilityBlueprintCompilerContext::PostCompileDiagnostics()
{
    FKismetCompilerContext::PostCompileDiagnostics();
    if (!Blueprint->ParentClass || !Blueprint->ParentClass->IsChildOf(UGAEGameplayAbility::StaticClass()))
    {
        MessageLog.Error(TEXT("A Gameplay Ability (State Machine) Blueprint must derive from GAEGameplayAbility."));
    }
}

void FGAEAbilityBlueprintCompilerContext::CopyTermDefaultsToDefaultObject(UObject* DefaultObject)
{
    FKismetCompilerContext::CopyTermDefaultsToDefaultObject(DefaultObject);
    UGAEGameplayAbility* Ability = Cast<UGAEGameplayAbility>(DefaultObject);
    const UGAEAbilityBlueprint* Asset = CastChecked<UGAEAbilityBlueprint>(Blueprint);
    if (!Ability)
    {
        return;
    }

    if (!Asset->bOverrideStateMachine && Asset->GetParentStateMachineBlueprint())
    {
        // Resolve through the parent CDO without serializing a link to its private subobject.
        Ability->InheritCompiledStateMachine();
        return;
    }

    const UGAEStateMachineGraph* Graph = Cast<UGAEStateMachineGraph>(Asset->StateMachineGraph);
    if (Graph)
    {
        if (ValidateGraph(*Graph, *Ability, MessageLog) && MessageLog.NumErrors == 0)
        {
            Ability->SetCompiledStateMachine(CompileGraph(*Graph, *Ability));
            if (Blueprint->Status == BS_UpToDate && MessageLog.NumWarnings > 0)
            {
                Blueprint->Status = BS_UpToDateWithWarnings;
            }
        }
        else
        {
            Ability->SetCompiledStateMachine(nullptr);
            Blueprint->Status = BS_Error;
        }
    }
}
