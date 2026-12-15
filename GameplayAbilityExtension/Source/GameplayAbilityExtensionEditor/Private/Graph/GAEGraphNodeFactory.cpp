#include "Graph/GAEGraphNodeFactory.h"

#include "Ability/GAEGameplayAbility.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Graph/GAEStateMachineGraph.h"
#include "Graph/GAETransitionLayout.h"
#include "Logging/TokenizedMessage.h"
#include "SGraphNode.h"
#include "SGraphPin.h"
#include "Styling/AppStyle.h"
#include "Toolkit/GAEAbilityBlueprintEditor.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "GAEGraphNode"

namespace
{
const FSlateRoundedBoxBrush StateFrame(FLinearColor::White, 7.0f);
const FSlateRoundedBoxBrush StateSurface(FLinearColor(0.055f, 0.066f, 0.084f), 5.0f);
const FSlateRoundedBoxBrush MarkerSurface(FLinearColor::White, 9.0f);

FText CompilerMessage(const UEdGraphNode& Node)
{
    return CastChecked<UGAEGraphNode>(&Node)->GetCompilerDiagnostic();
}

class SGAEGraphNode : public SGraphNode
{
public:
    SLATE_BEGIN_ARGS(SGAEGraphNode) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, UEdGraphNode* Node, TWeakPtr<FGAEAbilityBlueprintEditor> InEditor)
    {
        GraphNode = Node;
        Editor = MoveTemp(InEditor);
        SetCursor(EMouseCursor::CardinalCross);
        SetToolTipText(TAttribute<FText>::CreateSP(this, &SGAEGraphNode::GetNodeTooltip));
        UpdateGraphNode();
    }

protected:
    bool IsSelected() const
    {
        const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin();
        return Pinned && Pinned->IsMachineNodeSelected(GraphNode);
    }

    const UGAEGameplayAbility* DebugAbility() const
    {
        const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin();
        return Pinned ? Pinned->GetDebugAbility() : nullptr;
    }

    virtual FText GetNodeTooltip() const
    {
        const FText Issue = CompilerMessage(*GraphNode);
        return Issue.IsEmpty() ? GraphNode->GetNodeTitle(ENodeTitleType::FullTitle)
            : FText::Format(LOCTEXT("TitleAndIssue", "{0}\n\n{1}"), GraphNode->GetNodeTitle(ENodeTitleType::FullTitle), Issue);
    }

    FLinearColor DiagnosticColor() const
    {
        return GraphNode->ErrorType == EMessageSeverity::Error ? FLinearColor(0.91f, 0.24f, 0.23f)
            : FLinearColor(0.99f, 0.66f, 0.20f);
    }

    TWeakPtr<FGAEAbilityBlueprintEditor> Editor;
};

class SGAEStateCard final : public SGAEGraphNode
{
public:
    virtual void UpdateGraphNode() override
    {
        InputPins.Reset();
        OutputPins.Reset();
        InlineEditableText.Reset();

        const FText Symbol = GraphNode->IsA<UGAEGraphNode_Entry>() ? FText::FromString(TEXT("↳"))
            : GraphNode->IsA<UGAEGraphNode_Exit>() ? FText::FromString(TEXT("■"))
            : GraphNode->IsA<UGAEGraphNode_AnyState>() ? FText::FromString(TEXT("◇")) : FText::FromString(TEXT("●"));

        ContentScale.Bind(this, &SGraphNode::GetContentScale);
        GetOrAddSlot(ENodeZone::Center)
        [
            SNew(SBorder).BorderImage(&StateFrame).Padding(2.0f)
            .BorderBackgroundColor(this, &SGAEStateCard::FrameColor)
            [
                SNew(SBorder).BorderImage(&StateSurface).Padding(FMargin(5, 6))
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [MakePort(EGPD_Input)]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5, 0, 8, 0)
                    [SNew(STextBlock).Text(Symbol).ColorAndOpacity(this, &SGAEStateCard::SymbolColor)]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SAssignNew(InlineEditableText, SInlineEditableTextBlock)
                            .Text_Lambda([this]() { return GraphNode->GetNodeTitle(ENodeTitleType::EditableTitle); })
                            .Font(FAppStyle::GetFontStyle(TEXT("BoldFont")))
                            .IsReadOnly_Lambda([this]() { return !IsNodeEditable() || !GraphNode->GetCanRenameNode(); })
                            .IsSelected(this, &SGAEStateCard::IsSelectedExclusively)
                            .OnVerifyTextChanged(this, &SGAEStateCard::OnVerifyNameTextChanged)
                            .OnTextCommitted(this, &SGAEStateCard::OnNameTextCommited)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
                        [
                            SNew(STextBlock).Text(this, &SGAEStateCard::StateSummary)
                            .Visibility_Lambda([this]() { return GraphNode->IsA<UGAEGraphNode_State>()
                                ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                            .Font(FAppStyle::GetFontStyle(TEXT("SmallFont")))
                            .ColorAndOpacity(FLinearColor(0.48f, 0.59f, 0.71f))
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6, 0, 2, 0)
                    [
                        SNew(STextBlock).Text(FText::FromString(TEXT("!")))
                        .ColorAndOpacity_Lambda([this]() { return FSlateColor(DiagnosticColor()); })
                        .Visibility_Lambda([this]() { return CompilerMessage(*GraphNode).IsEmpty()
                            ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [MakePort(EGPD_Output)]
                ]
            ]
        ];
    }

private:
    TSharedRef<SWidget> MakePort(EEdGraphPinDirection Direction)
    {
        UEdGraphPin* Pin = CastChecked<UGAEGraphNode>(GraphNode)->FindPin(
            Direction == EGPD_Input ? TEXT("In") : TEXT("Out"), Direction);
        if (!Pin)
        {
            return SNullWidget::NullWidget;
        }

        const TSharedRef<SGraphPin> Widget = SNew(SGraphPin, Pin).SideToSideMargin(1.0f);
        Widget->SetShowLabel(false);
        Widget->SetOwner(SharedThis(this));
        if (Direction == EGPD_Input)
        {
            InputPins.Add(Widget);
        }
        else
        {
            OutputPins.Add(Widget);
        }
        return Widget;
    }

    FSlateColor SymbolColor() const
    {
        if (GraphNode->IsA<UGAEGraphNode_Exit>())
        {
            return FLinearColor(0.84f, 0.48f, 0.55f);
        }
        if (GraphNode->IsA<UGAEGraphNode_Entry>())
        {
            return FLinearColor(0.45f, 0.83f, 0.64f);
        }
        return FLinearColor(0.42f, 0.71f, 0.94f);
    }

    FSlateColor FrameColor() const
    {
        const UGAEGameplayAbility* Debug = DebugAbility();
        const UGAEStateMachineDefinition* Definition = Debug ? Debug->GetStateMachineDefinition() : nullptr;
        const int32 ActiveIndex = Debug ? Debug->GetCurrentStateIndex() : INDEX_NONE;
        if (IsSelected())
        {
            return FLinearColor(0.34f, 0.68f, 1.0f);
        }
        if (Definition && Definition->States.IsValidIndex(ActiveIndex) && Definition->States[ActiveIndex].Id == GraphNode->NodeGuid)
        {
            return FLinearColor(0.24f, 0.79f, 0.53f);
        }
        if (!CompilerMessage(*GraphNode).IsEmpty())
        {
            return DiagnosticColor();
        }
        return IsHovered() ? FLinearColor(0.24f, 0.33f, 0.44f) : FLinearColor(0.12f, 0.16f, 0.22f);
    }

    FText StateSummary() const
    {
        const UGAEGraphNode_State* State = Cast<UGAEGraphNode_State>(GraphNode);
        if (!State)
        {
            return FText::GetEmpty();
        }
        FText Label = FText::Format(LOCTEXT("Actions", "{0} {0}|plural(one=Action,other=Actions)"), State->State.Actions.Num());
        bool bTick = false;
        bool bOneSide = false;
        for (const UGAEAction* Action : State->State.Actions)
        {
            if (Action && Action->bEnabled)
            {
                bTick |= Action->bTick;
                bOneSide |= Action->bRunOnServer != Action->bRunOnClient;
            }
        }
        if (bTick)
        {
            Label = FText::Format(LOCTEXT("Tick", "{0} · Tick"), Label);
        }
        return bOneSide ? FText::Format(LOCTEXT("OneSide", "{0} · S/C"), Label) : Label;
    }
};

class SGAETransitionMarker final : public SGAEGraphNode
{
public:
    virtual void UpdateGraphNode() override
    {
        InlineEditableText.Reset();
        ContentScale.Bind(this, &SGraphNode::GetContentScale);
        GetOrAddSlot(ENodeZone::Center)
        [
            SNew(SBox).WidthOverride(24.0f).HeightOverride(22.0f)
            [
                SNew(SBorder).BorderImage(&MarkerSurface).BorderBackgroundColor(this, &SGAETransitionMarker::MarkerColor)
                .HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0)
                [
                    SNew(STextBlock)
                    .Text_Lambda([this]() { return CompilerMessage(*GraphNode).IsEmpty() ? FText::FromString(TEXT("➜"))
                        : FText::FromString(TEXT("!")); })
                    .Font(FAppStyle::GetFontStyle(TEXT("BoldFont")))
                    .ColorAndOpacity(FLinearColor(0.022f, 0.037f, 0.058f))
                    .RenderTransform_Lambda([this]() -> TOptional<FSlateRenderTransform>
                    {
                        return CompilerMessage(*GraphNode).IsEmpty()
                            ? FSlateRenderTransform(FQuat2D(Angle)) : FSlateRenderTransform();
                    })
                    .RenderTransformPivot(FVector2D(0.5))
                ]
            ]
        ];
        GetOrAddSlot(ENodeZone::BottomCenter)
        [
            SAssignNew(RenameField, SBox).WidthOverride(140.0f).Visibility(EVisibility::Collapsed)
            [
                SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder"))).Padding(4)
                [
                    SAssignNew(InlineEditableText, SInlineEditableTextBlock)
                    .Text_Lambda([this]() { return GraphNode->GetNodeTitle(ENodeTitleType::EditableTitle); })
                    .IsReadOnly_Lambda([this]() { return !IsNodeEditable(); })
                    .IsSelected(this, &SGAETransitionMarker::IsSelectedExclusively)
                    .OnEnterEditingMode_Lambda([this]() { RenameField->SetVisibility(EVisibility::Visible); })
                    .OnExitEditingMode_Lambda([this]() { RenameField->SetVisibility(EVisibility::Collapsed); })
                    .OnVerifyTextChanged(this, &SGAETransitionMarker::OnVerifyNameTextChanged)
                    .OnTextCommitted(this, &SGAETransitionMarker::OnNameTextCommited)
                ]
            ]
        ];
    }

    virtual bool RequiresSecondPassLayout() const override { return true; }
    virtual void MoveTo(const FVector2f&, FNodeSet&, bool) override {}
    virtual FVector2f GetPosition2f() const override { return Position.Get(SGraphNode::GetPosition2f()); }

    virtual void PerformSecondPassLayout(const TMap<UObject*, TSharedRef<SNode>>& Widgets) const override
    {
        const UGAEGraphNode_Transition* Edge = CastChecked<UGAEGraphNode_Transition>(GraphNode);
        const TSharedRef<SNode>* SourceWidget = Widgets.Find(Edge->Source());
        const TSharedRef<SNode>* TargetWidget = Widgets.Find(Edge->Target());
        if (!SourceWidget || !TargetWidget)
        {
            Position.Reset();
            return;
        }

        const auto Bounds = [](const TSharedRef<SNode>& Widget)
        {
            const FVector2f TopLeft = Widget->GetPosition2f();
            return FBox2f(TopLeft, TopLeft + FVector2f(Widget->GetDesiredSize()));
        };
        const FGAETransitionLayout Layout = FGAETransitionLayout::Between(Edge, Bounds(*SourceWidget), Bounds(*TargetWidget));
        Position = Layout.MarkerCenter - FVector2f(GetDesiredSize()) * 0.5f;
        Angle = FMath::Atan2(Layout.Direction.Y, Layout.Direction.X);
    }

private:
    FSlateColor MarkerColor() const
    {
        const FLinearColor Normal(0.47f, 0.63f, 0.78f);
        const FLinearColor Highlight(0.59f, 0.85f, 1.0f);
        if (!CompilerMessage(*GraphNode).IsEmpty())
        {
            return (IsSelected() || IsHovered()) ? FMath::Lerp(DiagnosticColor(), FLinearColor::White, 0.25f) : DiagnosticColor();
        }
        if (IsHovered() || IsSelected())
        {
            return Highlight;
        }
        if (const UGAEGameplayAbility* Debug = DebugAbility())
        {
            const UGAEStateMachineDefinition* Definition = Debug->GetStateMachineDefinition();
            const FGAEStateMachineInstance& Instance = Debug->GetStateMachineInstance();
            if (Definition && Definition->Transitions.IsValidIndex(Instance.LastTransition) &&
                Definition->Transitions[Instance.LastTransition].Id == GraphNode->NodeGuid)
            {
                const float Alpha = FMath::Clamp(1.0 - (FPlatformTime::Seconds() - Instance.LastTransitionTime) / 1.8, 0.0, 1.0);
                return FMath::Lerp(Normal, FLinearColor(0.32f, 0.88f, 0.58f), Alpha);
            }
        }
        return Normal;
    }

    mutable TOptional<FVector2f> Position;
    mutable float Angle = 0.0f;
    TSharedPtr<SBox> RenameField;
};
}

TSharedPtr<SGraphNode> FGAEGraphNodeFactory::CreateNodeWidget(UEdGraphNode* Node)
{
    if (Node->IsA<UGAEGraphNode_Transition>())
    {
        return SNew(SGAETransitionMarker, Node, Editor);
    }
    if (Node->IsA<UGAEGraphNode>())
    {
        return SNew(SGAEStateCard, Node, Editor);
    }
    return FGraphNodeFactory::CreateNodeWidget(Node);
}

#undef LOCTEXT_NAMESPACE
