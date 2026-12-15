#include "Graph/GAEStateMachineGraph.h"

#include "Blueprint/GAEAbilityBlueprint.h"
#include "ConnectionDrawingPolicy.h"
#include "EdGraph/EdGraphPin.h"
#include "Framework/Commands/GenericCommands.h"
#include "Graph/GAETransitionLayout.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Layout/ArrangedChildren.h"
#include "Logging/TokenizedMessage.h"
#include "Rendering/DrawElements.h"
#include "SGraphNode.h"
#include "SGraphPanel.h"
#include "SGraphPin.h"
#include "ScopedTransaction.h"
#include "ToolMenu.h"

#define LOCTEXT_NAMESPACE "GAEStateMachineGraph"

namespace
{
const FName FlowPin(TEXT("GAEFlow"));

UGAEGraphNode* AddNode(UEdGraph& Graph, UClass* Class, const FVector2D& Position)
{
    Graph.Modify();
    UGAEGraphNode* Node = NewObject<UGAEGraphNode>(&Graph, Class, NAME_None, RF_Transactional);
    Graph.AddNode(Node, true, false);
    Node->CreateNewGuid();
    Node->PostPlacedNewNode();
    Node->AllocateDefaultPins();
    Node->NodePosX = FMath::RoundToInt(Position.X);
    Node->NodePosY = FMath::RoundToInt(Position.Y);
    if (UGAEGraphNode_State* State = Cast<UGAEGraphNode_State>(Node))
    {
        State->State.Name = MakeUniqueObjectName(&Graph, Class, TEXT("State"));
        State->State.Id = Node->NodeGuid;
    }
    else if (UGAEGraphNode_Transition* Transition = Cast<UGAEGraphNode_Transition>(Node))
    {
        Transition->Transition.Id = Node->NodeGuid;
    }
    return Node;
}

UGAEGraphNode* GetLinkedNode(const UEdGraphPin* Pin)
{
    return Pin && Pin->LinkedTo.Num() == 1 ? Cast<UGAEGraphNode>(Pin->LinkedTo[0]->GetOwningNode()) : nullptr;
}

struct FGAEAddNodeAction : FEdGraphSchemaAction
{
    FGAEAddNodeAction(UClass* InClass, FText Name)
        : FEdGraphSchemaAction(LOCTEXT("Nodes", "State Machine"), Name, FText::GetEmpty(), 0), Class(InClass)
    {
    }

    virtual UEdGraphNode* PerformAction(UEdGraph* Graph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelect) override
    {
        const FScopedTransaction Transaction(LOCTEXT("AddNode", "Add State Machine Node"));
        UGAEGraphNode* Node = AddNode(*Graph, Class, FVector2D(Location));
        if (FromPin)
        {
            UEdGraphPin* ToPin = FromPin->Direction == EGPD_Output ? Node->Input() : Node->Output();
            if (ToPin)
            {
                Graph->GetSchema()->TryCreateConnection(FromPin, ToPin);
            }
        }
        Node->UpdateBlueprint();
        Graph->NotifyGraphChanged();
        if (bSelect)
        {
            Graph->SelectNodeSet({Node});
        }
        return Node;
    }

    UClass* Class;
};

class FGAEConnectionDrawingPolicy : public FConnectionDrawingPolicy
{
public:
    using FConnectionDrawingPolicy::FConnectionDrawingPolicy;

    virtual void Draw(TMap<TSharedRef<SWidget>, FArrangedWidget>& Pins, FArrangedChildren& Nodes) override
    {
        NodeIndices.Reset();
        if (Nodes.Num() > 0)
        {
            if (const TSharedPtr<SGraphPanel> Panel = StaticCastSharedRef<SGraphNode>(Nodes[0].Widget)->GetOwnerPanel())
            {
                SetSelectedNodes(Panel->GetSelectedGraphNodes());
            }
        }
        for (int32 Index = 0; Index < Nodes.Num(); ++Index)
        {
            NodeIndices.Add(StaticCastSharedRef<SGraphNode>(Nodes[Index].Widget)->GetNodeObj(), Index);
        }
        FConnectionDrawingPolicy::Draw(Pins, Nodes);
    }

    virtual void DetermineLinkGeometry(FArrangedChildren& Nodes, TSharedRef<SWidget>& OutputWidget,
        UEdGraphPin* Output, UEdGraphPin* Input, FArrangedWidget*& Start, FArrangedWidget*& End) override
    {
        const UGAEGraphNode_Transition* Transition = Cast<UGAEGraphNode_Transition>(Input->GetOwningNode());
        const UGAEGraphNode* Target = Transition ? Transition->Target() : Cast<UGAEGraphNode>(Input->GetOwningNode());
        const int32* From = NodeIndices.Find(Output->GetOwningNode());
        const int32* To = NodeIndices.Find(Target);
        Start = From ? &Nodes[*From] : PinGeometries->Find(OutputWidget);
        if (To)
        {
            End = &Nodes[*To];
        }
        else if (Target)
        {
            // The graph panel also supplies approximate pin positions for off-screen nodes.
            const TSharedPtr<SGraphPin>* TargetWidget = PinToPinWidgetMap.Find(Target->Input());
            if (TargetWidget && TargetWidget->IsValid())
            {
                End = PinGeometries->Find(TargetWidget->ToSharedRef());
            }
        }
    }

    virtual void DetermineWiringStyle(UEdGraphPin* Output, UEdGraphPin* Input, FConnectionParams& Params) override
    {
        FConnectionDrawingPolicy::DetermineWiringStyle(Output, Input, Params);
        const bool bSelected = Input && SelectedGraphNodes.Contains(Input->GetOwningNode());
        Params.WireThickness = bSelected ? 2.5f : 1.5f;
        Params.WireColor = bSelected ? FLinearColor(0.35f, 0.72f, 1.0f) : FLinearColor(0.52f, 0.62f, 0.73f);
        if (HoveredPins.Num())
        {
            ApplyHoverDeemphasis(Output, Input, Params.WireThickness, Params.WireColor);
        }
    }

    virtual void DrawSplineWithArrow(const FGeometry& Start, const FGeometry& End, const FConnectionParams& Params) override
    {
        const auto Bounds = [](const FGeometry& Geometry)
        {
            return FBox2f(FVector2f(Geometry.LocalToAbsolute(FVector2f::ZeroVector)),
                FVector2f(Geometry.LocalToAbsolute(Geometry.GetLocalSize())));
        };
        const UGAEGraphNode_Transition* Edge = Params.AssociatedPin2
            ? Cast<UGAEGraphNode_Transition>(Params.AssociatedPin2->GetOwningNode()) : nullptr;
        const FGAETransitionLayout Layout = FGAETransitionLayout::Between(Edge, Bounds(Start), Bounds(End), ZoomFactor);
        for (int32 Index = 1; Index < Layout.Path.Num(); ++Index)
        {
            DrawConnection(WireLayerID, Layout.Path[Index - 1], Layout.Path[Index], Params);
        }
        DrawArrow(Layout.Path[Layout.Path.Num() - 2], Layout.Path.Last(), Params);
    }

    virtual void DrawSplineWithArrow(const FVector2f& Start, const FVector2f& End, const FConnectionParams& Params) override
    {
        DrawConnection(WireLayerID, Start, End, Params);
        DrawArrow(Start, End, Params);
    }

    virtual FVector2f ComputeSplineTangent(const FVector2f& Start, const FVector2f& End) const override
    {
        return End - Start;
    }

private:
    void DrawArrow(const FVector2f& Start, const FVector2f& End, const FConnectionParams& Params)
    {
        const FVector2f Direction = (End - Start).GetSafeNormal();
        const FVector2f Side(-Direction.Y, Direction.X);
        const FVector2f Base = End - Direction * (9.0f * ZoomFactor);
        FSlateDrawElement::MakeLines(DrawElementsList, ArrowLayerID, FPaintGeometry(),
            {Base - Side * (4.5f * ZoomFactor), End, Base + Side * (4.5f * ZoomFactor)},
            ESlateDrawEffect::None, Params.WireColor, true, Params.WireThickness);
    }

    TMap<const UEdGraphNode*, int32> NodeIndices;
};
}

UGAEStateMachineGraph* UGAEStateMachineGraph::Create(UGAEAbilityBlueprint& Blueprint)
{
    UGAEStateMachineGraph* Graph = CastChecked<UGAEStateMachineGraph>(FBlueprintEditorUtils::CreateNewGraph(
        &Blueprint, NAME_None, StaticClass(), UGAEStateMachineSchema::StaticClass()));
    Graph->bAllowDeletion = false;
    Graph->SetFlags(RF_Transactional);
    Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
    return Graph;
}

UGAEAbilityBlueprint* UGAEStateMachineGraph::GetAbilityBlueprint() const
{
    return GetTypedOuter<UGAEAbilityBlueprint>();
}

void UGAEStateMachineGraph::MarkChanged()
{
    if (UGAEAbilityBlueprint* Blueprint = GetAbilityBlueprint())
    {
        FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
    }
}

void UGAEGraphNode::AllocateDefaultPins()
{
    CreatePin(EGPD_Input, FlowPin, TEXT("In"));
    CreatePin(EGPD_Output, FlowPin, TEXT("Out"));
}

FText UGAEGraphNode::GetCompilerDiagnostic() const
{
    return bHasCompilerMessage && ErrorType <= EMessageSeverity::Warning
        ? FText::FromString(ErrorMsg) : FText::GetEmpty();
}

bool UGAEGraphNode::CanCreateUnderSpecifiedSchema(const UEdGraphSchema* Schema) const
{
    return Schema && Schema->IsA<UGAEStateMachineSchema>();
}

void UGAEGraphNode::NodeConnectionListChanged()
{
    Super::NodeConnectionListChanged();
    UpdateBlueprint();
}

void UGAEGraphNode::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
    Super::PostEditChangeProperty(Event);
    UpdateBlueprint();
    if (UEdGraph* Graph = GetGraph())
    {
        Graph->NotifyGraphChanged();
    }
}

void UGAEGraphNode::GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
    Super::GetNodeContextMenuActions(Menu, Context);
    if (!Context->bIsDebugging && CanUserDeleteNode())
    {
        FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("GAENode"), LOCTEXT("Node", "Node"));
        Section.AddMenuEntry(FGenericCommands::Get().Delete);
        if (CanDuplicateNode())
        {
            Section.AddMenuEntry(FGenericCommands::Get().Copy);
        }
        if (GetCanRenameNode())
        {
            Section.AddMenuEntry(FGenericCommands::Get().Rename);
        }
    }
}

void UGAEGraphNode::UpdateBlueprint()
{
    if (UGAEStateMachineGraph* Graph = Cast<UGAEStateMachineGraph>(GetGraph()))
    {
        Graph->MarkChanged();
    }
}

void UGAEGraphNode_Entry::AllocateDefaultPins()
{
    CreatePin(EGPD_Output, FlowPin, TEXT("Out"));
}

FText UGAEGraphNode_Entry::GetNodeTitle(ENodeTitleType::Type Type) const
{
    return LOCTEXT("Entry", "Entry");
}

void UGAEGraphNode_AnyState::AllocateDefaultPins()
{
    CreatePin(EGPD_Output, FlowPin, TEXT("Out"));
}

FText UGAEGraphNode_AnyState::GetNodeTitle(ENodeTitleType::Type Type) const
{
    return LOCTEXT("AnyState", "Any State");
}

FText UGAEGraphNode_State::GetNodeTitle(ENodeTitleType::Type Type) const
{
    return FText::FromName(State.Name);
}

void UGAEGraphNode_State::OnRenameNode(const FString& NewName)
{
    State.Name = FName(*NewName);
    UpdateBlueprint();
}

void UGAEGraphNode_Exit::AllocateDefaultPins()
{
    CreatePin(EGPD_Input, FlowPin, TEXT("In"));
}

FText UGAEGraphNode_Exit::GetNodeTitle(ENodeTitleType::Type Type) const
{
    return FText::FromName(ExitName);
}

void UGAEGraphNode_Exit::OnRenameNode(const FString& NewName)
{
    ExitName = FName(*NewName);
    UpdateBlueprint();
}

FText UGAEGraphNode_Transition::GetNodeTitle(ENodeTitleType::Type Type) const
{
    if (Type == ENodeTitleType::EditableTitle)
    {
        return TransitionName.IsNone() ? FText::GetEmpty() : FText::FromName(TransitionName);
    }
    const UGAEGraphNode* From = Source();
    const UGAEGraphNode* To = Target();
    const FText FromName = From && !From->IsA<UGAEGraphNode_Transition>()
        ? From->GetNodeTitle(ENodeTitleType::ListView) : LOCTEXT("MissingSource", "Missing source");
    const FText ToName = To && !To->IsA<UGAEGraphNode_Transition>()
        ? To->GetNodeTitle(ENodeTitleType::ListView) : LOCTEXT("MissingTarget", "Missing target");
    const FText Mode = StaticEnum<EGAETransitionNetMode>()->GetDisplayNameTextByValue(static_cast<int64>(Transition.NetMode));
    const FText Route = FText::Format(LOCTEXT("TransitionTitle", "{0} → {1}  ·  Priority {2}  ·  {3}"),
        FromName, ToName, Transition.Priority, Mode);
    return TransitionName.IsNone() ? Route
        : FText::Format(LOCTEXT("NamedTransitionTitle", "{0} ({1})"), FText::FromName(TransitionName), Route);
}

void UGAEGraphNode_Transition::OnRenameNode(const FString& NewName)
{
    TransitionName = FName(*NewName.TrimStartAndEnd());
    UpdateBlueprint();
}

void UGAEGraphNode_Transition::PinConnectionListChanged(UEdGraphPin* Pin)
{
    Super::PinConnectionListChanged(Pin);
    NodeConnectionListChanged();
}

void UGAEGraphNode_Transition::NodeConnectionListChanged()
{
    Super::NodeConnectionListChanged();
    if ((!Source() || !Target()) && GetGraph() && GetGraph()->Nodes.Contains(this))
    {
        Modify();
        DestroyNode();
    }
}

UGAEGraphNode* UGAEGraphNode_Transition::Source() const
{
    return GetLinkedNode(Input());
}

UGAEGraphNode* UGAEGraphNode_Transition::Target() const
{
    return GetLinkedNode(Output());
}

void UGAEStateMachineSchema::CreateDefaultNodesForGraph(UEdGraph& Graph) const
{
    AddNode(Graph, UGAEGraphNode_Entry::StaticClass(), FVector2D::ZeroVector);
}

void UGAEStateMachineSchema::GetGraphContextActions(FGraphContextMenuBuilder& Menu) const
{
    Menu.AddAction(MakeShared<FGAEAddNodeAction>(UGAEGraphNode_State::StaticClass(), LOCTEXT("State", "State")));
    if (!Menu.FromPin || !Menu.FromPin->GetOwningNode()->IsA<UGAEGraphNode_Entry>())
    {
        Menu.AddAction(MakeShared<FGAEAddNodeAction>(UGAEGraphNode_Exit::StaticClass(), LOCTEXT("Exit", "Exit")));
    }
    if (!Menu.FromPin && !Menu.CurrentGraph->Nodes.ContainsByPredicate([](const UEdGraphNode* Node)
        { return Node->IsA<UGAEGraphNode_AnyState>(); }))
    {
        Menu.AddAction(MakeShared<FGAEAddNodeAction>(UGAEGraphNode_AnyState::StaticClass(), LOCTEXT("AnyState", "Any State")));
    }
}

const FPinConnectionResponse UGAEStateMachineSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
    if (!A || !B || A->Direction == B->Direction)
    {
        return {CONNECT_RESPONSE_DISALLOW, LOCTEXT("InvalidPins", "Connect a state output to a state input")};
    }
    const UEdGraphPin* Out = A->Direction == EGPD_Output ? A : B;
    const UEdGraphPin* In = Out == A ? B : A;
    const UEdGraphNode* From = Out->GetOwningNode();
    const UEdGraphNode* To = In->GetOwningNode();
    if (!(From->IsA<UGAEGraphNode_Entry>() || From->IsA<UGAEGraphNode_State>() || From->IsA<UGAEGraphNode_AnyState>()) ||
        !(To->IsA<UGAEGraphNode_State>() || To->IsA<UGAEGraphNode_Exit>()))
    {
        return {CONNECT_RESPONSE_DISALLOW, LOCTEXT("InvalidNodes", "Connect an Entry, State or Any State to a State or Exit")};
    }

    if (From->IsA<UGAEGraphNode_Entry>())
    {
        if (!To->IsA<UGAEGraphNode_State>())
        {
            return {CONNECT_RESPONSE_DISALLOW, LOCTEXT("EntryTarget", "Entry must connect to a State")};
        }
        const ECanCreateConnectionResponse Replace = Out == A ? CONNECT_RESPONSE_BREAK_OTHERS_A : CONNECT_RESPONSE_BREAK_OTHERS_B;
        return {Out->LinkedTo.IsEmpty() ? CONNECT_RESPONSE_MAKE : Replace, LOCTEXT("EntryLink", "Set initial state")};
    }
    return {CONNECT_RESPONSE_MAKE_WITH_CONVERSION_NODE, LOCTEXT("CreateTransition", "Create transition")};
}

FLinearColor UGAEStateMachineSchema::GetPinTypeColor(const FEdGraphPinType& PinType) const
{
    return FLinearColor(0.35f, 0.72f, 0.95f);
}

bool UGAEStateMachineSchema::TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const
{
    if (CanCreateConnection(A, B).Response == CONNECT_RESPONSE_DISALLOW)
    {
        return false;
    }

    const FScopedTransaction Transaction(LOCTEXT("Connect", "Connect State Machine Nodes"));
    A->Modify();
    B->Modify();
    return Super::TryCreateConnection(A, B);
}

bool UGAEStateMachineSchema::CreateAutomaticConversionNodeAndConnections(UEdGraphPin* A, UEdGraphPin* B) const
{
    UEdGraphPin* Out = A->Direction == EGPD_Output ? A : B;
    UEdGraphPin* In = Out == A ? B : A;
    UEdGraphNode* From = Out->GetOwningNode();
    UEdGraphNode* To = In->GetOwningNode();
    const FVector2D Position((From->NodePosX + To->NodePosX) * 0.5, (From->NodePosY + To->NodePosY) * 0.5 + (From == To ? 115 : 50));
    UGAEGraphNode* Transition = AddNode(*From->GetGraph(), UGAEGraphNode_Transition::StaticClass(), Position);
    Out->MakeLinkTo(Transition->Input());
    Transition->Output()->MakeLinkTo(In);
    Transition->UpdateBlueprint();
    From->GetGraph()->NotifyGraphChanged();
    return true;
}

FConnectionDrawingPolicy* UGAEStateMachineSchema::CreateConnectionDrawingPolicy(int32 BackLayer, int32 FrontLayer,
    float Zoom, const FSlateRect& Clip, FSlateWindowElementList& Elements, UEdGraph* Graph) const
{
    return new FGAEConnectionDrawingPolicy(BackLayer, FrontLayer, Zoom, Clip, Elements);
}

#undef LOCTEXT_NAMESPACE
