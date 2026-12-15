#include "Toolkit/GAEAbilityBlueprintEditor.h"

#include "Ability/GAEGameplayAbility.h"
#include "Blueprint/GAEAbilityBlueprint.h"
#include "BlueprintEditorContext.h"
#include "BlueprintEditorModes.h"
#include "BlueprintEditorSettings.h"
#include "BlueprintEditorTabs.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Application/SlateApplication.h"
#include "Graph/GAEGraphClipboard.h"
#include "Graph/GAEGraphNodeFactory.h"
#include "Graph/GAEStateMachineGraph.h"
#include "GraphEditor.h"
#include "GraphEditorActions.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IDetailsView.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Logging/TokenizedMessage.h"
#include "PropertyEditorModule.h"
#include "SBlueprintEditorToolbar.h"
#include "ScopedTransaction.h"
#include "SGraphNode.h"
#include "SGraphPanel.h"
#include "Styling/AppStyle.h"
#include "Toolkit/GAEActionsPanel.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "WorkflowOrientedApp/WorkflowTabFactory.h"

#define LOCTEXT_NAMESPACE "GAEAbilityEditor"

const FName FGAEAbilityBlueprintEditor::StateMachineMode(TEXT("GAEStateMachine"));
const FName FGAEAbilityBlueprintEditor::MachineGraphTab(TEXT("GAEMachineGraph"));
const FName FGAEAbilityBlueprintEditor::ActionsTab(TEXT("GAEStateActions"));
const FName FGAEAbilityBlueprintEditor::MachineDetailsTab(TEXT("GAEMachineDetails"));
const FName FGAEAbilityBlueprintEditor::EventLogTab(TEXT("GAEEventLog"));

namespace
{
using FTabMethod = TSharedRef<SWidget> (FGAEAbilityBlueprintEditor::*)();

class SGAEStateMachineGraphEditor final : public SGraphEditor
{
public:
    void Construct(const FArguments& Args, FExecuteAction AlignHorizontally)
    {
        SGraphEditor::Construct(Args);
        LayoutCommands->MapAction(FGraphEditorCommands::Get().StraightenConnections,
            MoveTemp(AlignHorizontally), EUIActionRepeatMode::RepeatEnabled);
    }

    virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
    {
        // Handle the existing Blueprint shortcut before the inner graph editor processes it.
        const SGraphPanel* Panel = GetGraphPanel();
        if (Panel && Panel->HasUserFocus(Event.GetUserIndex()).IsSet() && LayoutCommands->ProcessCommandBindings(Event))
        {
            return FReply::Handled();
        }
        return SGraphEditor::OnPreviewKeyDown(Geometry, Event);
    }

private:
    TSharedRef<FUICommandList> LayoutCommands = MakeShared<FUICommandList>();
};

class FGAETab final : public FWorkflowTabFactory
{
public:
    FGAETab(const FName& Name, FText Label, const TSharedRef<FGAEAbilityBlueprintEditor>& InEditor, FTabMethod InMethod)
        : FWorkflowTabFactory(Name, InEditor), Editor(InEditor), Method(InMethod)
    {
        TabLabel = MoveTemp(Label);
        ViewMenuDescription = TabLabel;
        bIsSingleton = true;
    }

    virtual TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override
    {
        const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin();
        return Pinned.IsValid() ? (Pinned.Get()->*Method)() : SNullWidget::NullWidget;
    }

private:
    TWeakPtr<FGAEAbilityBlueprintEditor> Editor;
    FTabMethod Method;
};

class FGAEApplicationMode final : public FBlueprintEditorApplicationMode
{
public:
    explicit FGAEApplicationMode(const TSharedRef<FGAEAbilityBlueprintEditor>& Editor)
        : FBlueprintEditorApplicationMode(Editor, FGAEAbilityBlueprintEditor::StateMachineMode,
            [](FName) { return LOCTEXT("StateMachineMode", "State Machine"); }, false, true)
    {
        using E = FGAEAbilityBlueprintEditor;
        BlueprintEditorTabFactories.RegisterFactory(MakeShared<FGAETab>(E::MachineGraphTab,
            LOCTEXT("MachineGraph", "State Machine"), Editor, &E::MakeMachineGraph));
        BlueprintEditorTabFactories.RegisterFactory(MakeShared<FGAETab>(E::ActionsTab,
            LOCTEXT("StateActions", "State Actions"), Editor, &E::MakeActions));
        BlueprintEditorTabFactories.RegisterFactory(MakeShared<FGAETab>(E::MachineDetailsTab,
            LOCTEXT("Details", "Details"), Editor, &E::MakeDetails));
        BlueprintEditorTabFactories.RegisterFactory(MakeShared<FGAETab>(E::EventLogTab,
            LOCTEXT("EventLog", "Event Log"), Editor, &E::MakeEventLog));

        TabLayout = FTabManager::NewLayout(TEXT("GAE_StateMachineEditor_v1"))
            ->AddArea(FTabManager::NewPrimaryArea()->SetOrientation(Orient_Horizontal)
                ->Split(FTabManager::NewStack()->SetSizeCoefficient(0.18f)
                    ->AddTab(FBlueprintEditorTabs::MyBlueprintID, ETabState::OpenedTab))
                ->Split(FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)->SetSizeCoefficient(0.58f)
                    ->Split(FTabManager::NewStack()->SetSizeCoefficient(0.72f)->SetHideTabWell(true)
                        ->AddTab(E::MachineGraphTab, ETabState::OpenedTab))
                    ->Split(FTabManager::NewStack()->SetSizeCoefficient(0.28f)
                        ->AddTab(E::ActionsTab, ETabState::OpenedTab)
                        ->AddTab(FBlueprintEditorTabs::CompilerResultsID, ETabState::OpenedTab)
                        ->AddTab(E::EventLogTab, ETabState::ClosedTab)
                        ->SetForegroundTab(E::ActionsTab)))
                ->Split(FTabManager::NewStack()->SetSizeCoefficient(0.24f)
                    ->AddTab(E::MachineDetailsTab, ETabState::OpenedTab)
                    ->AddTab(FBlueprintEditorTabs::DetailsID, ETabState::ClosedTab)
                    ->AddTab(FBlueprintEditorTabs::DefaultEditorID, ETabState::ClosedTab)
                    ->SetForegroundTab(E::MachineDetailsTab)));

        if (UToolMenu* Toolbar = Editor->RegisterModeToolbarIfUnregistered(GetModeName()))
        {
            Editor->GetToolbarBuilder()->AddCompileToolbar(Toolbar);
            Editor->GetToolbarBuilder()->AddBlueprintGlobalOptionsToolbar(Toolbar);
            Editor->GetToolbarBuilder()->AddDebuggingToolbar(Toolbar);
        }
    }
};

class SGAEEventLog final : public SCompoundWidget
{
    using ThisClass = SGAEEventLog;
public:
    SLATE_BEGIN_ARGS(SGAEEventLog) {}
        SLATE_ARGUMENT(TWeakPtr<FGAEAbilityBlueprintEditor>, Editor)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Editor = Args._Editor;
        ChildSlot[SAssignNew(ScrollBox, SScrollBox)];
        RegisterActiveTimer(0.15f, FWidgetActiveTimerDelegate::CreateSP(this, &ThisClass::Refresh));
    }

private:
    EActiveTimerReturnType Refresh(double Time, float Delta)
    {
        const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin();
        const UGAEGameplayAbility* Ability = Pinned ? Pinned->GetDebugAbility() : nullptr;
        const FGAEStateMachineInstance* Machine = Ability ? &Ability->GetStateMachineInstance() : nullptr;
        const double LastEventTime = Machine && !Machine->DebugEvents.IsEmpty() ? Machine->DebugEvents.Last().TimeSeconds : 0;
        if (bInitialized && LastEventTime == EventTime && PreviousAbility.Get() == Ability)
        {
            return EActiveTimerReturnType::Continue;
        }
        bInitialized = true;
        PreviousAbility = Ability;
        EventTime = LastEventTime;
        ScrollBox->ClearChildren();

        if (!Machine || Machine->DebugEvents.IsEmpty())
        {
            ScrollBox->AddSlot().Padding(8)[SNew(STextBlock).Text(Ability
                ? LOCTEXT("NoEvents", "No state machine events to display.")
                : LOCTEXT("ChooseDebug", "Select a Gameplay Ability instance in the debug dropdown."))];
        }
        else
        {
            const double FirstTime = Machine->DebugEvents[0].TimeSeconds;
            for (const FGAEEvent& Event : Machine->DebugEvents)
            {
                const FText Source = StaticEnum<EGAEEventSource>()->GetDisplayNameTextByValue(static_cast<int64>(Event.Source));
                const FString Line = FString::Printf(TEXT("%6.3fs  %s  %s  %s"), Event.TimeSeconds - FirstTime, *Source.ToString(),
                    Event.Tag.IsValid() ? *Event.Tag.ToString() : TEXT(""),
                    Event.StateIndex == INDEX_NONE ? TEXT("") : *FString::Printf(TEXT("State %d"), Event.StateIndex));
                ScrollBox->AddSlot().Padding(8, 2)[SNew(STextBlock).Text(FText::FromString(Line))];
            }
            ScrollBox->ScrollToEnd();
        }
        return EActiveTimerReturnType::Continue;
    }

    TWeakPtr<FGAEAbilityBlueprintEditor> Editor;
    TWeakObjectPtr<const UGAEGameplayAbility> PreviousAbility;
    TSharedPtr<SScrollBox> ScrollBox;
    double EventTime = 0;
    bool bInitialized = false;
};

void AddModeButtons(UToolMenu& Toolbar)
{
    FToolMenuSection& Section = Toolbar.FindOrAddSection(TEXT("GAEModes"));
    if (Section.FindEntry(TEXT("GAESwitchModes")))
    {
        return;
    }

    Section.AddDynamicEntry(TEXT("GAESwitchModes"), FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& Target)
    {
        const UBlueprintEditorToolMenuContext* Context = Target.FindContext<UBlueprintEditorToolMenuContext>();
        const TSharedPtr<FBlueprintEditor> Base = Context ? Context->BlueprintEditor.Pin() : nullptr;
        if (!Base || !Base->GetBlueprintObj() || !Base->GetBlueprintObj()->IsA<UGAEAbilityBlueprint>())
        {
            return;
        }

        const bool bInMachine = Base->IsModeCurrent(FGAEAbilityBlueprintEditor::StateMachineMode);
        const FName Destination = bInMachine ? FBlueprintEditorApplicationModes::StandardBlueprintEditorMode
            : FGAEAbilityBlueprintEditor::StateMachineMode;
        Target.AddEntry(FToolMenuEntry::InitToolBarButton(TEXT("GAEMode"),
            FUIAction(FExecuteAction::CreateSP(Base.ToSharedRef(), &FBlueprintEditor::SetCurrentMode, Destination)),
            bInMachine ? LOCTEXT("SwitchGraph", "Graph") : LOCTEXT("SwitchMachine", "State Machine"),
            bInMachine ? LOCTEXT("OpenGraph", "Open the Blueprint graph") : LOCTEXT("OpenMachine", "Open the state machine"),
            FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("ClassIcon.Blueprint"))));
    }));
}
}

void FGAEAbilityBlueprintEditor::RegisterApplicationModes(const TArray<UBlueprint*>& Blueprints, bool bDefaults, bool bNewlyCreated)
{
    FBlueprintEditor::RegisterApplicationModes(Blueprints, bDefaults, false);
    if (!GetAbilityBlueprint())
    {
        return;
    }

    FToolMenuOwnerScoped Owner(TEXT("GameplayAbilityExtensionEditor"));
    FName ParentToolbar;
    const FName BaseToolbar = FAssetEditorToolkit::GetToolMenuToolbarName(ParentToolbar);
    AddModeButtons(*UToolMenus::Get()->ExtendMenu(BaseToolbar));
    const TSharedRef<FGAEAbilityBlueprintEditor> Self = StaticCastSharedRef<FGAEAbilityBlueprintEditor>(SharedThis(this));
    AddApplicationMode(StateMachineMode, MakeShared<FGAEApplicationMode>(Self));
    SetCurrentMode(StateMachineMode);
}

UGAEAbilityBlueprint* FGAEAbilityBlueprintEditor::GetAbilityBlueprint() const
{
    return Cast<UGAEAbilityBlueprint>(GetBlueprintObj());
}

bool FGAEAbilityBlueprintEditor::IsInAScriptingMode() const
{
    return IsModeCurrent(StateMachineMode) || FBlueprintEditor::IsInAScriptingMode();
}

bool FGAEAbilityBlueprintEditor::CanEditMachine() const
{
    const UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    return InEditingMode() && Asset && (!Asset->GetParentStateMachineBlueprint() || Asset->bOverrideStateMachine);
}

bool FGAEAbilityBlueprintEditor::CanEditActions() const
{
    return CanEditMachine() && SelectedState.IsValid();
}

const UGAEGameplayAbility* FGAEAbilityBlueprintEditor::GetDebugAbility() const
{
    const UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    return Asset ? Cast<UGAEGameplayAbility>(Asset->GetObjectBeingDebugged()) : nullptr;
}

TSharedRef<SWidget> FGAEAbilityBlueprintEditor::MakeMachineGraph()
{
    TSharedPtr<SBox> Host;
    TSharedRef<SWidget> Content = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(8, 4)
        [
            SNew(SCheckBox)
            .Visibility(this, &ThisClass::GetOverrideVisibility)
            .IsEnabled_Lambda([this]() { return InEditingMode(); })
            .IsChecked(this, &ThisClass::GetOverrideCheck)
            .OnCheckStateChanged(this, &ThisClass::ToggleOverride)
            .ToolTipText(LOCTEXT("OverrideHelp", "Edit a copy of the inherited state machine. Disabling the override restores inheritance."))
            [SNew(STextBlock).Text(LOCTEXT("Override", "Override State Machine"))]
        ]
        + SVerticalBox::Slot().FillHeight(1.0f)
        [SAssignNew(Host, SBox)];
    GraphHost = Host;
    RebuildGraph();
    return Content;
}

void FGAEAbilityBlueprintEditor::RebuildGraph()
{
    const TSharedPtr<SBox> Host = GraphHost.Pin();
    const UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    if (!Host || !Asset)
    {
        return;
    }

    UpdateGraphSelection({});
    UEdGraph* Graph = Asset->GetEffectiveStateMachineGraph();
    if (!Graph)
    {
        Host->SetContent(SNew(STextBlock).Text(LOCTEXT("NoGraph", "The parent Blueprint has no state machine graph.")));
        MachineGraph.Reset();
        MachineCommands.Reset();
        return;
    }

    // SGraphEditor appends the supplied commands as a weak parent command list.
    MachineCommands = MakeShared<FUICommandList>();
    MachineCommands->MapAction(FGenericCommands::Get().Delete, FExecuteAction::CreateSP(this, &ThisClass::DeleteNodes),
        FCanExecuteAction::CreateSP(this, &ThisClass::CanDeleteNodes));
    MachineCommands->MapAction(FGenericCommands::Get().Rename, FExecuteAction::CreateSP(this, &ThisClass::RenameNode),
        FCanExecuteAction::CreateSPLambda(this, [this]() { return GetRenamableNode() != nullptr; }));
    MachineCommands->MapAction(FGenericCommands::Get().Copy, FExecuteAction::CreateSP(this, &ThisClass::CopyNodes),
        FCanExecuteAction::CreateSP(this, &ThisClass::CanCopyNodes));
    MachineCommands->MapAction(FGenericCommands::Get().Paste, FExecuteAction::CreateSP(this, &ThisClass::PasteNodes),
        FCanExecuteAction::CreateSP(this, &ThisClass::CanPasteNodes));

    SGraphEditor::FGraphEditorEvents Events;
    Events.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(this, &ThisClass::UpdateGraphSelection);
    Events.OnTextCommitted = FOnNodeTextCommitted::CreateSP(this, &FBlueprintEditor::OnNodeTitleCommitted);
    Events.OnMouseButtonDown = SGraphEditor::FOnMouseButtonDown::CreateSP(this, &ThisClass::FocusMachineGraph);
    const TSharedRef<SGraphEditor> Widget = SNew(SGAEStateMachineGraphEditor,
        FExecuteAction::CreateSP(this, &ThisClass::AlignSelectedNodesHorizontally))
        .AdditionalCommands(MachineCommands)
        .IsEditable(this, &ThisClass::CanEditMachine)
        .GraphEvents(Events)
        .GraphToEdit(Graph);
    Widget->SetNodeFactory(MakeShared<FGAEGraphNodeFactory>(SharedThis(this)));
    MachineGraph = Widget;
    Host->SetContent(Widget);
}

FReply FGAEAbilityBlueprintEditor::FocusMachineGraph(const FGeometry&, const FPointerEvent& Event)
{
    if (const TSharedPtr<SGraphEditor> Editor = MachineGraph.Pin())
    {
        if (SGraphPanel* Panel = Editor->GetGraphPanel())
        {
            FSlateApplication::Get().SetUserFocus(Event.GetUserIndex(), Panel->AsShared(), EFocusCause::Mouse);
        }
    }
    return FReply::Unhandled();
}

void FGAEAbilityBlueprintEditor::Compile()
{
    const bool bCompilingStateMachine = IsModeCurrent(StateMachineMode);
    FBlueprintEditor::Compile();
    if (!bCompilingStateMachine || (CachedNumErrors == 0 && CachedNumWarnings == 0))
    {
        return;
    }

    if (!IsModeCurrent(StateMachineMode))
    {
        SetCurrentMode(StateMachineMode);
    }
    if (CachedNumErrors > 0 && GetDefault<UBlueprintEditorSettings>()->bJumpToNodeErrors)
    {
        const UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
        if (const UEdGraph* Graph = Asset ? Asset->GetEffectiveStateMachineGraph() : nullptr)
        {
            for (const UEdGraphNode* Node : Graph->Nodes)
            {
                if (Node->bHasCompilerMessage && Node->ErrorType == EMessageSeverity::Error)
                {
                    JumpToHyperlink(Node, false);
                    break;
                }
            }
        }
    }
    GetTabManager()->TryInvokeTab(FBlueprintEditorTabs::CompilerResultsID);
}

bool FGAEAbilityBlueprintEditor::IsMachineNodeSelected(const UEdGraphNode* Node) const
{
    if (const TSharedPtr<SGraphEditor> Graph = MachineGraph.Pin())
    {
        return Graph->GetSelectedNodes().Contains(const_cast<UEdGraphNode*>(Node));
    }
    return false;
}

TSharedRef<SWidget> FGAEAbilityBlueprintEditor::MakeActions()
{
    const TSharedRef<SGAEActionsPanel> Panel = SNew(SGAEActionsPanel)
        .Editor(StaticCastSharedRef<FGAEAbilityBlueprintEditor>(SharedThis(this)));
    ActionsPanel = Panel;
    return Panel;
}

TSharedRef<SWidget> FGAEAbilityBlueprintEditor::MakeDetails()
{
    FDetailsViewArgs Args;
    Args.bAllowSearch = true;
    Args.bHideSelectionTip = true;
    Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;

    const TSharedRef<IDetailsView> Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateDetailView(Args);
    Details->SetIsPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled::CreateSP(this, &ThisClass::CanEditMachine));
    Details->SetIsPropertyReadOnlyDelegate(FIsPropertyReadOnly::CreateLambda([WeakThis = TWeakPtr<FBlueprintEditor>(SharedThis(this))]
        (const FPropertyAndParent& Property)
    {
        const TSharedPtr<FBlueprintEditor> Editor = WeakThis.Pin();
        const UBlueprint* Asset = Editor ? Editor->GetBlueprintObj() : nullptr;
        const UGAEGameplayAbility* Defaults = Asset && Asset->GeneratedClass ? Asset->GeneratedClass->GetDefaultObject<UGAEGameplayAbility>() : nullptr;
        if (!Defaults)
        {
            return false;
        }
        const FName Name = Property.Property.GetFName();
        return (Name == GET_MEMBER_NAME_CHECKED(UGAEAction, bRunOnClient) &&
                Defaults->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::ServerOnly) ||
            (Name == GET_MEMBER_NAME_CHECKED(UGAEAction, bRunOnServer) &&
                Defaults->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::LocalOnly);
    }));
    Details->OnFinishedChangingProperties().AddSPLambda(this, [this](const FPropertyChangedEvent&)
    {
        MachineChanged();
    });
    MachineDetails = Details;
    SelectActions({});
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(5)
        [
            SNew(SBorder).Padding(8)
            .BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
            .Visibility_Lambda([this]() { return GetSelectedCompilerDiagnostics().IsEmpty()
                ? EVisibility::Collapsed : EVisibility::Visible; })
            [
                SNew(STextBlock)
                .Text(this, &ThisClass::GetSelectedCompilerDiagnostics)
                .AutoWrapText(true)
            ]
        ]
        + SVerticalBox::Slot().FillHeight(1.0f)
        [Details];
}

FText FGAEAbilityBlueprintEditor::GetSelectedCompilerDiagnostics() const
{
    TArray<FText> Messages;
    for (const TWeakObjectPtr<UObject>& Selected : GraphSelection)
    {
        if (const UGAEGraphNode* Node = Cast<UGAEGraphNode>(Selected.Get()))
        {
            const FText Message = Node->GetCompilerDiagnostic();
            if (!Message.IsEmpty())
            {
                Messages.Add(Message);
            }
        }
    }
    return FText::Join(FText::FromString(TEXT("\n")), Messages);
}

TSharedRef<SWidget> FGAEAbilityBlueprintEditor::MakeEventLog()
{
    return SNew(SGAEEventLog).Editor(StaticCastSharedRef<FGAEAbilityBlueprintEditor>(SharedThis(this)));
}

void FGAEAbilityBlueprintEditor::UpdateGraphSelection(const TSet<UObject*>& Selection)
{
    SelectedState.Reset();
    GraphSelection.Reset();
    TArray<UObject*> Objects;
    for (UObject* Object : Selection)
    {
        if (IsValid(Object))
        {
            GraphSelection.Add(Object);
            Objects.Add(Object);
            if (Selection.Num() == 1)
            {
                SelectedState = Cast<UGAEGraphNode_State>(Object);
            }
        }
    }
    RefreshActions();
    SelectActions(Objects);
}

void FGAEAbilityBlueprintEditor::SelectActions(const TArray<UObject*>& Actions)
{
    const TSharedPtr<IDetailsView> Details = MachineDetails.Pin();
    if (!Details)
    {
        return;
    }
    TArray<UObject*> Selection = Actions;
    if (Selection.IsEmpty())
    {
        for (const TWeakObjectPtr<UObject>& Object : GraphSelection)
        {
            if (Object.IsValid())
            {
                Selection.Add(Object.Get());
            }
        }
    }
    Details->SetObjects(Selection);
}

void FGAEAbilityBlueprintEditor::MachineChanged()
{
    if (CanEditMachine())
    {
        if (UGAEStateMachineGraph* Graph = Cast<UGAEStateMachineGraph>(GetAbilityBlueprint()->StateMachineGraph))
        {
            Graph->MarkChanged();
            Graph->NotifyGraphChanged();
        }
        RefreshActions();
    }
}

void FGAEAbilityBlueprintEditor::RefreshActions()
{
    if (const TSharedPtr<SGAEActionsPanel> Panel = ActionsPanel.Pin())
    {
        Panel->Refresh();
    }
}

ECheckBoxState FGAEAbilityBlueprintEditor::GetOverrideCheck() const
{
    const UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    return Asset && Asset->bOverrideStateMachine ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

EVisibility FGAEAbilityBlueprintEditor::GetOverrideVisibility() const
{
    const UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    return Asset && Asset->GetParentStateMachineBlueprint() ? EVisibility::Visible : EVisibility::Collapsed;
}

void FGAEAbilityBlueprintEditor::ToggleOverride(ECheckBoxState Check)
{
    UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    if (!Asset || !Asset->GetParentStateMachineBlueprint() || !InEditingMode())
    {
        return;
    }

    const FScopedTransaction Transaction(LOCTEXT("OverrideTransaction", "Override State Machine"));
    Asset->Modify();
    const bool bOverride = Check == ECheckBoxState::Checked;
    if (bOverride && !Asset->StateMachineGraph)
    {
        const UEdGraph* ParentGraph = Asset->GetEffectiveStateMachineGraph();
        Asset->StateMachineGraph = ParentGraph ? DuplicateObject<UEdGraph>(ParentGraph, Asset)
            : UGAEStateMachineGraph::Create(*Asset);
    }
    Asset->bOverrideStateMachine = bOverride;
    FBlueprintEditorUtils::MarkBlueprintAsModified(Asset);
    RebuildGraph();
}

void FGAEAbilityBlueprintEditor::DeleteNodes()
{
    const TSharedPtr<SGraphEditor> GraphEditor = MachineGraph.Pin();
    UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    if (!GraphEditor || !Asset || !Asset->StateMachineGraph || !CanDeleteNodes())
    {
        return;
    }

    const FScopedTransaction Transaction(LOCTEXT("DeleteNodes", "Delete State Machine Nodes"));
    Asset->Modify();
    Asset->StateMachineGraph->Modify();
    const FGraphPanelSelectionSet Selection = GraphEditor->GetSelectedNodes();
    GraphEditor->ClearSelectionSet();
    for (UObject* Object : Selection)
    {
        UEdGraphNode* Node = Cast<UEdGraphNode>(Object);
        if (Node && Node->CanUserDeleteNode() && Asset->StateMachineGraph->Nodes.Contains(Node))
        {
            Node->Modify();
            Node->DestroyNode();
        }
    }
    MachineChanged();
}

bool FGAEAbilityBlueprintEditor::CanDeleteNodes() const
{
    const TSharedPtr<SGraphEditor> Editor = MachineGraph.Pin();
    if (Editor && CanEditMachine())
    {
        for (const UObject* Object : Editor->GetSelectedNodes())
        {
            const UGAEGraphNode* Node = Cast<UGAEGraphNode>(Object);
            if (Node && Node->GetGraph() == Editor->GetCurrentGraph() && Node->CanUserDeleteNode())
            {
                return true;
            }
        }
    }
    return false;
}

bool FGAEAbilityBlueprintEditor::CanCopyNodes() const
{
    const TSharedPtr<SGraphEditor> Editor = MachineGraph.Pin();
    return Editor && GAEGraphClipboard::CanCopy(Editor->GetSelectedNodes());
}

bool FGAEAbilityBlueprintEditor::CanPasteNodes() const
{
    if (!CanEditMachine())
    {
        return false;
    }
    FString Text;
    FPlatformApplicationMisc::ClipboardPaste(Text);
    return GAEGraphClipboard::IsClipboardText(Text);
}

void FGAEAbilityBlueprintEditor::CopyNodes()
{
    if (const TSharedPtr<SGraphEditor> Editor = MachineGraph.Pin())
    {
        const UGAEStateMachineGraph* Graph = Cast<UGAEStateMachineGraph>(Editor->GetCurrentGraph());
        if (Graph)
        {
            const FString Text = GAEGraphClipboard::Export(*Graph, Editor->GetSelectedNodes());
            if (!Text.IsEmpty())
            {
                FPlatformApplicationMisc::ClipboardCopy(*Text);
            }
        }
    }
}

void FGAEAbilityBlueprintEditor::PasteNodes()
{
    const TSharedPtr<SGraphEditor> Editor = MachineGraph.Pin();
    const UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    UGAEStateMachineGraph* Graph = Asset ? Cast<UGAEStateMachineGraph>(Asset->StateMachineGraph) : nullptr;
    if (!Editor || !Graph || Graph != Editor->GetCurrentGraph() || !CanEditMachine())
    {
        return;
    }

    FString Text;
    FPlatformApplicationMisc::ClipboardPaste(Text);
    const TSet<UEdGraphNode*> Pasted = GAEGraphClipboard::Import(*Graph, Text, Editor->GetPasteLocation2f());
    if (!Pasted.IsEmpty())
    {
        TSet<const UEdGraphNode*> Selection;
        for (const UEdGraphNode* Node : Pasted)
        {
            Selection.Add(Node);
        }
        Graph->SelectNodeSet(MoveTemp(Selection), true);
    }
}

void FGAEAbilityBlueprintEditor::AlignSelectedNodesHorizontally()
{
    const TSharedPtr<SGraphEditor> Editor = MachineGraph.Pin();
    SGraphPanel* Panel = Editor ? Editor->GetGraphPanel() : nullptr;
    const UEdGraph* Graph = Editor ? Editor->GetCurrentGraph() : nullptr;
    if (!Panel || !Graph || !CanEditMachine())
    {
        return;
    }

    struct FSelectedCard
    {
        UGAEGraphNode* Node;
        FVector2f Size;
    };
    TArray<FSelectedCard> Cards;
    for (UObject* Object : Editor->GetSelectedNodes())
    {
        UGAEGraphNode* Node = Cast<UGAEGraphNode>(Object);
        if (!Node || Node->GetGraph() != Graph || !Graph->Nodes.Contains(Node) || Node->IsA<UGAEGraphNode_Transition>())
        {
            continue;
        }
        if (const TSharedPtr<SGraphNode> Widget = Panel->GetNodeWidgetFromGuid(Node->NodeGuid))
        {
            if (Widget->GetDesiredSize().IsNearlyZero())
            {
                Widget->SlatePrepass(1.0f);
            }
            Cards.Add({Node, FVector2f(Widget->GetDesiredSize())});
        }
    }
    if (Cards.Num() < 2)
    {
        return;
    }

    Cards.Sort([](const FSelectedCard& A, const FSelectedCard& B)
    {
        if (A.Node->NodePosX != B.Node->NodePosX)
        {
            return A.Node->NodePosX < B.Node->NodePosX;
        }
        if (A.Node->NodePosY != B.Node->NodePosY)
        {
            return A.Node->NodePosY < B.Node->NodePosY;
        }
        return A.Node->NodeGuid < B.Node->NodeGuid;
    });

    const FSelectedCard& Anchor = Cards[0];
    const float CenterY = Anchor.Node->NodePosY + Anchor.Size.Y * 0.5f;
    const int32 Gap = 2 * SNodePanel::GetSnapGridSize();
    int32 NextX = Anchor.Node->NodePosX;
    bool bMovedAny = false;
    FScopedTransaction Transaction(LOCTEXT("AlignStateMachineNodes", "Align State Machine Nodes Horizontally"));
    for (const FSelectedCard& Card : Cards)
    {
        UGAEGraphNode& Node = *Card.Node;
        const int32 X = FMath::Max(Node.NodePosX, NextX);
        const int32 Y = FMath::RoundToInt(CenterY - Card.Size.Y * 0.5f);
        if (Node.NodePosX != X || Node.NodePosY != Y)
        {
            Node.Modify();
            Node.NodePosX = X;
            Node.NodePosY = Y;
            bMovedAny = true;
        }
        NextX = X + FMath::CeilToInt(Card.Size.X) + Gap;
    }

    if (bMovedAny)
    {
        // Transition positions are calculated in the graph panel's second layout pass.
        Panel->Invalidate(EInvalidateWidgetReason::Layout);
    }
    else
    {
        Transaction.Cancel();
    }
}

UEdGraphNode* FGAEAbilityBlueprintEditor::GetRenamableNode() const
{
    const TSharedPtr<SGraphEditor> Editor = MachineGraph.Pin();
    if (!Editor || !CanEditMachine() || Editor->GetSelectedNodes().Num() != 1)
    {
        return nullptr;
    }
    UGAEGraphNode* Node = Cast<UGAEGraphNode>(*Editor->GetSelectedNodes().CreateConstIterator());
    return Node && Node->GetCanRenameNode() && Node->GetGraph() == Editor->GetCurrentGraph() ? Node : nullptr;
}

void FGAEAbilityBlueprintEditor::RenameNode()
{
    if (UEdGraphNode* Node = GetRenamableNode())
    {
        MachineGraph.Pin()->JumpToNode(Node, true);
    }
}

void FGAEAbilityBlueprintEditor::JumpToHyperlink(const UObject* Object, bool bRequestRename)
{
    if (const UGAEGraphNode* Node = Cast<UGAEGraphNode>(Object))
    {
        if (!IsModeCurrent(StateMachineMode))
        {
            SetCurrentMode(StateMachineMode);
        }
        if (!MachineGraph.IsValid())
        {
            GetTabManager()->TryInvokeTab(MachineGraphTab);
        }
        if (const TSharedPtr<SGraphEditor> GraphEditor = MachineGraph.Pin())
        {
            if (Node->GetGraph() == GraphEditor->GetCurrentGraph())
            {
                GraphEditor->JumpToNode(Node, bRequestRename);
            }
        }
        return;
    }
    FBlueprintEditor::JumpToHyperlink(Object, bRequestRename);
}

void FGAEAbilityBlueprintEditor::RefreshAfterUndo()
{
    const TSharedPtr<SGraphEditor> GraphEditor = MachineGraph.Pin();
    const UGAEAbilityBlueprint* Asset = GetAbilityBlueprint();
    if (Asset && (!GraphEditor || GraphEditor->GetCurrentGraph() != Asset->GetEffectiveStateMachineGraph()))
    {
        RebuildGraph();
    }
    else if (GraphEditor)
    {
        UpdateGraphSelection(GraphEditor->GetSelectedNodes());
    }
}

void FGAEAbilityBlueprintEditor::PostUndo(bool bSuccess)
{
    FBlueprintEditor::PostUndo(bSuccess);
    if (bSuccess)
    {
        RefreshAfterUndo();
    }
}

void FGAEAbilityBlueprintEditor::PostRedo(bool bSuccess)
{
    FBlueprintEditor::PostRedo(bSuccess);
    if (bSuccess)
    {
        RefreshAfterUndo();
    }
}

#undef LOCTEXT_NAMESPACE
