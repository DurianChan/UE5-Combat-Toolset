#include "Graph/GAEGraphClipboard.h"

#include "Blueprint/GAEAbilityBlueprint.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphUtilities.h"
#include "Graph/GAEStateMachineGraph.h"
#include "Logging/TokenizedMessage.h"
#include "ScopedTransaction.h"
#include "Transitions/GAEBuiltinTriggers.h"

#define LOCTEXT_NAMESPACE "GAEGraphClipboard"

namespace
{
const TCHAR* ClipboardHeader = TEXT("GAE_STATE_GRAPH_V1");

struct FEdgeEndpoints
{
    FGuid Source;
    FGuid Target;
};

FName UniqueStateName(FName Original, TSet<FName>& UsedNames)
{
    FName Name = Original.IsNone() ? FName(TEXT("State")) : Original;
    const FString BaseName = Name.ToString();
    for (int32 Suffix = 1; UsedNames.Contains(Name); ++Suffix)
    {
        Name = FName(*FString::Printf(TEXT("%s_Copy%d"), *BaseName, Suffix));
    }
    UsedNames.Add(Name);
    return Name;
}
}

bool GAEGraphClipboard::CanCopy(const TSet<UObject*>& Selection)
{
    for (const UObject* Object : Selection)
    {
        if (const UGAEGraphNode* Node = Cast<UGAEGraphNode>(Object); Node && Node->CanDuplicateNode())
        {
            return true;
        }
    }
    return false;
}

bool GAEGraphClipboard::IsClipboardText(const FString& Text)
{
    return Text.StartsWith(ClipboardHeader, ESearchCase::CaseSensitive);
}

FString GAEGraphClipboard::Export(const UGAEStateMachineGraph& Graph, const TSet<UObject*>& Selection)
{
    TSet<UObject*> ExportNodes;
    FString Header = FString(ClipboardHeader) + TEXT("\n") + Graph.GetPathName() + TEXT("\n");
    for (UEdGraphNode* Node : Graph.Nodes)
    {
        const UGAEGraphNode* MachineNode = Cast<UGAEGraphNode>(Node);
        if (!MachineNode || !MachineNode->CanDuplicateNode())
        {
            continue;
        }
        if (const UGAEGraphNode_Transition* Edge = Cast<UGAEGraphNode_Transition>(Node))
        {
            UGAEGraphNode* Source = Edge->Source();
            UGAEGraphNode* Target = Edge->Target();
            if (Source && Target && (Selection.Contains(Node) ||
                (Source->CanDuplicateNode() && Target->CanDuplicateNode() && Selection.Contains(Source) && Selection.Contains(Target))))
            {
                Header += FString::Printf(TEXT("%s %s %s\n"),
                    *Node->NodeGuid.ToString(), *Source->NodeGuid.ToString(), *Target->NodeGuid.ToString());
                ExportNodes.Add(Node);
            }
        }
        else if (Selection.Contains(Node))
        {
            ExportNodes.Add(Node);
        }
    }
    if (ExportNodes.IsEmpty())
    {
        return {};
    }

    FString ObjectText;
    FEdGraphUtilities::ExportNodesToText(MoveTemp(ExportNodes), ObjectText);
    return Header + TEXT("\n") + ObjectText;
}

TSet<UEdGraphNode*> GAEGraphClipboard::Import(UGAEStateMachineGraph& Graph, const FString& Text, FVector2f Location)
{
    FString Header;
    FString Objects;
    if (!IsClipboardText(Text) || !Text.Replace(TEXT("\r\n"), TEXT("\n")).Split(TEXT("\n\n"), &Header, &Objects) ||
        !FEdGraphUtilities::CanImportNodesFromText(&Graph, Objects))
    {
        return {};
    }

    TArray<FString> HeaderLines;
    Header.ParseIntoArrayLines(HeaderLines, false);
    if (HeaderLines.Num() < 2 || HeaderLines[0] != ClipboardHeader)
    {
        return {};
    }
    const bool bSameGraph = HeaderLines[1] == Graph.GetPathName();
    TMap<FGuid, FEdgeEndpoints> Endpoints;
    for (int32 Index = 2; Index < HeaderLines.Num(); ++Index)
    {
        TArray<FString> Fields;
        HeaderLines[Index].ParseIntoArray(Fields, TEXT(" "), true);
        FGuid EdgeId;
        FEdgeEndpoints Edge;
        if (Fields.Num() == 3 && FGuid::Parse(Fields[0], EdgeId) &&
            FGuid::Parse(Fields[1], Edge.Source) && FGuid::Parse(Fields[2], Edge.Target))
        {
            Endpoints.Add(EdgeId, Edge);
        }
    }

    TMap<FGuid, UGAEGraphNode*> OriginalNodes;
    TSet<FName> UsedNames;
    for (UEdGraphNode* Node : Graph.Nodes)
    {
        if (UGAEGraphNode* MachineNode = Cast<UGAEGraphNode>(Node); MachineNode && bSameGraph)
        {
            OriginalNodes.Add(Node->NodeGuid, MachineNode);
        }
        if (const UGAEGraphNode_State* State = Cast<UGAEGraphNode_State>(Node))
        {
            UsedNames.Add(State->State.Name);
        }
    }

    FScopedTransaction Transaction(LOCTEXT("PasteNodes", "Paste State Machine Nodes"));
    Graph.Modify();
    if (UGAEAbilityBlueprint* Blueprint = Graph.GetAbilityBlueprint())
    {
        Blueprint->Modify();
    }

    TSet<UEdGraphNode*> Imported;
    FEdGraphUtilities::ImportNodesFromText(&Graph, Objects, Imported);
    TMap<FGuid, UGAEGraphNode*> CopiedNodes;
    TMap<const UGAEGraphNode*, TMap<FGuid, FGuid>> ActionIds;
    FVector2f Center = FVector2f::ZeroVector;
    int32 CardCount = 0;
    for (UEdGraphNode* Node : Imported)
    {
        if (UGAEGraphNode* MachineNode = Cast<UGAEGraphNode>(Node); MachineNode && !Node->IsA<UGAEGraphNode_Transition>())
        {
            CopiedNodes.Add(Node->NodeGuid, MachineNode);
            Center += FVector2f(Node->NodePosX, Node->NodePosY);
            ++CardCount;
            Node->CreateNewGuid();
            if (UGAEGraphNode_State* State = Cast<UGAEGraphNode_State>(Node))
            {
                State->State.Id = Node->NodeGuid;
                State->State.Name = UniqueStateName(State->State.Name, UsedNames);
                TMap<FGuid, FGuid>& Remap = ActionIds.Add(State);
                for (UGAEAction* Action : State->State.Actions)
                {
                    if (Action)
                    {
                        const FGuid Previous = Action->Id;
                        Action->SetFlags(RF_Transactional);
                        Action->Id = FGuid::NewGuid();
                        Remap.Add(Previous, Action->Id);
                    }
                }
            }
        }
    }
    if (CardCount > 0)
    {
        Center /= static_cast<float>(CardCount);
    }

    const auto FindEndpoint = [&CopiedNodes, &OriginalNodes](const FGuid& Guid) -> UGAEGraphNode*
    {
        if (UGAEGraphNode* Node = CopiedNodes.FindRef(Guid))
        {
            return Node;
        }
        return OriginalNodes.FindRef(Guid);
    };

    for (auto It = Imported.CreateIterator(); It; ++It)
    {
        UGAEGraphNode* Node = Cast<UGAEGraphNode>(*It);
        if (!Node || !Node->CanDuplicateNode())
        {
            (*It)->DestroyNode();
            It.RemoveCurrent();
            continue;
        }
        if (UGAEGraphNode_Transition* Edge = Cast<UGAEGraphNode_Transition>(Node))
        {
            const FEdgeEndpoints* Link = Endpoints.Find(Edge->NodeGuid);
            UGAEGraphNode* From = Link ? FindEndpoint(Link->Source) : nullptr;
            UGAEGraphNode* To = Link ? FindEndpoint(Link->Target) : nullptr;
            if (!From || !To || !Edge->Input() || !Edge->Output() ||
                Graph.GetSchema()->CanCreateConnection(From->Output(), To->Input()).Response != CONNECT_RESPONSE_MAKE_WITH_CONVERSION_NODE)
            {
                Edge->DestroyNode();
                It.RemoveCurrent();
                continue;
            }
            if (Edge->Source() != From || Edge->Target() != To)
            {
                Edge->Input()->BreakAllPinLinks(false);
                Edge->Output()->BreakAllPinLinks(false);
                From->Output()->MakeLinkTo(Edge->Input());
                Edge->Output()->MakeLinkTo(To->Input());
            }
            Edge->CreateNewGuid();
            Edge->Transition.Id = Edge->NodeGuid;
            if (const TMap<FGuid, FGuid>* Remap = ActionIds.Find(From))
            {
                for (UGAETransitionTrigger* Trigger : Edge->Transition.Triggers)
                {
                    if (UGAETrigger_ActionFinished* Finished = Cast<UGAETrigger_ActionFinished>(Trigger))
                    {
                        if (const FGuid* NewId = Remap->Find(Finished->ActionId))
                        {
                            Finished->ActionId = *NewId;
                        }
                    }
                }
            }
        }
        Node->NodePosX = FMath::RoundToInt(Location.X + Node->NodePosX - Center.X);
        Node->NodePosY = FMath::RoundToInt(Location.Y + Node->NodePosY - Center.Y);
        Node->bHasCompilerMessage = false;
        Node->ErrorType = EMessageSeverity::Info;
        Node->ErrorMsg.Reset();
    }

    if (Imported.IsEmpty())
    {
        Transaction.Cancel();
    }
    else
    {
        Graph.MarkChanged();
        Graph.NotifyGraphChanged();
    }
    return Imported;
}

#undef LOCTEXT_NAMESPACE
