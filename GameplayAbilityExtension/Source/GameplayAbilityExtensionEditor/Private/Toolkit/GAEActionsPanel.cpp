#include "Toolkit/GAEActionsPanel.h"

#include "Ability/GAEGameplayAbility.h"
#include "Actions/GAEAction.h"
#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "Core/GAEDeveloperSettings.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Editor.h"
#include "Exporters/Exporter.h"
#include "Factories.h"
#include "Graph/GAEStateMachineGraph.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/DataValidation.h"
#include "Misc/StringOutputDevice.h"
#include "ScopedTransaction.h"
#include "SourceCodeNavigation.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateIconFinder.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Toolkit/GAEAbilityBlueprintEditor.h"
#include "UnrealExporter.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "GAEActionsPanel"

namespace
{
const TCHAR* ClipboardPrefix = TEXT("GAE_ACTIONS_V1\n");

FText ActionName(const UGAEAction* Action)
{
    return Action ? (Action->DisplayName.IsEmpty() ? Action->GetClass()->GetDisplayNameText() : Action->DisplayName)
        : LOCTEXT("EmptyAction", "Missing Action");
}

bool MatchesClassPath(FStringView PackageName, const FString& ClassPath)
{
    const auto* Settings = GetDefault<UGAEDeveloperSettings>();
    if (Settings->AllowedActionClasses.ContainsByPredicate([&ClassPath](const FSoftClassPath& Path)
        { return Path.ToString() == ClassPath; }))
    {
        return true;
    }
    return Settings->BlueprintScanPaths.IsEmpty() || Settings->BlueprintScanPaths.ContainsByPredicate([PackageName](const FString& Path)
    {
        const FString Prefix = Path.EndsWith(TEXT("/")) ? Path : Path + TEXT("/");
        return PackageName.StartsWith(Prefix);
    });
}

class FGAEActionClassFilter final : public IClassViewerFilter
{
public:
    static bool Allows(const UClass* Class)
    {
        return Class && Class->IsChildOf<UGAEAction>() &&
            !Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_Hidden) &&
            !Class->HasMetaData(TEXT("GAEHidden")) &&
            (!Class->ClassGeneratedBy || MatchesClassPath(Class->GetOutermost()->GetName(), Class->GetPathName()));
    }

    virtual bool IsClassAllowed(const FClassViewerInitializationOptions& Options, const UClass* Class,
        TSharedRef<FClassViewerFilterFuncs> Funcs) override
    {
        return Allows(Class);
    }

    virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& Options,
        const TSharedRef<const IUnloadedBlueprintData> Class, TSharedRef<FClassViewerFilterFuncs> Funcs) override
    {
        const FTopLevelAssetPath Path = Class->GetClassPathName();
        return Class->IsChildOf(UGAEAction::StaticClass()) &&
            !Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_Hidden) &&
            MatchesClassPath(Path.GetPackageName().ToString(), Path.ToString());
    }
};

class FGAEActionTextFactory final : public FCustomizableTextObjectFactory
{
public:
    explicit FGAEActionTextFactory(UGAEGraphNode_State& InOwner)
        : FCustomizableTextObjectFactory(GWarn), Owner(InOwner) {}

    TArray<TObjectPtr<UGAEAction>> Imported;

protected:
    virtual bool CanCreateClass(UClass* Class, bool& bOmitSubObjs) const override
    {
        return FGAEActionClassFilter::Allows(Class) ||
            (Class->IsChildOf<UGAECondition>() && !Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated));
    }

    virtual void UpdateObjectName(UClass* Class, UObject* Parent, FName& Name) override
    {
        if (Parent == &Owner)
        {
            Name = MakeUniqueObjectName(Parent, Class, Name);
        }
    }

    virtual void ProcessConstructedObject(UObject* Object) override
    {
        if (UGAEAction* Action = Cast<UGAEAction>(Object); Action && Action->GetOuter() == &Owner)
        {
            Action->Id = FGuid::NewGuid();
            Imported.Add(Action);
        }
    }

private:
    UGAEGraphNode_State& Owner;
};

class FGAEActionDrag final : public FDecoratedDragDropOp
{
public:
    DRAG_DROP_OPERATOR_TYPE(FGAEActionDrag, FDecoratedDragDropOp)

    static TSharedRef<FGAEActionDrag> Create(UGAEAction& Action)
    {
        const TSharedRef<FGAEActionDrag> Op = MakeShared<FGAEActionDrag>();
        Op->Item = &Action;
        Op->DefaultHoverText = ActionName(&Action);
        Op->Construct();
        return Op;
    }

    TWeakObjectPtr<UGAEAction> Item;
};

void MoveAction(TArray<TObjectPtr<UGAEAction>>& Actions, int32 From, int32 To)
{
    if (From != To)
    {
        TObjectPtr<UGAEAction> Item = Actions[From];
        Actions.RemoveAt(From);
        Actions.Insert(Item, To);
    }
}
}

void SGAEActionsPanel::Construct(const FArguments& Args)
{
    Editor = Args._Editor;
    ChildSlot
    [
        SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(4)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().Padding(2)
            [
                SAssignNew(AddMenu, SComboButton)
                .IsEnabled(this, &ThisClass::CanEdit)
                .OnGetMenuContent(this, &ThisClass::MakeClassPicker)
                .ButtonContent()[SNew(STextBlock).Text(LOCTEXT("Add", "Add Action"))]
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(2)
            [
                SNew(SButton).Text(LOCTEXT("Delete", "Delete"))
                .IsEnabled_Lambda([this] { return CanEdit() && HasSelection(); }).OnClicked(this, &ThisClass::DeleteActions)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(2)
            [
                SNew(SButton).Text(LOCTEXT("Duplicate", "Duplicate"))
                .IsEnabled_Lambda([this] { return CanEdit() && HasSelection(); }).OnClicked(this, &ThisClass::DuplicateActions)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(2)
            [
                SNew(SButton).Text(LOCTEXT("Copy", "Copy")).IsEnabled(this, &ThisClass::HasSelection)
                .OnClicked(this, &ThisClass::CopyActions)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(2)
            [
                SNew(SButton).Text(LOCTEXT("Paste", "Paste")).IsEnabled(this, &ThisClass::CanEdit).OnClicked(this, &ThisClass::PasteActions)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(2)
            [
                SNew(SButton).Text(LOCTEXT("MoveUp", "Up"))
                .IsEnabled_Lambda([this] { return CanEdit() && HasSelection(); }).OnClicked(this, &ThisClass::MoveActions, -1)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(2)
            [
                SNew(SButton).Text(LOCTEXT("MoveDown", "Down"))
                .IsEnabled_Lambda([this] { return CanEdit() && HasSelection(); }).OnClicked(this, &ThisClass::MoveActions, 1)
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(8, 4)
        [
            SNew(STextBlock)
            .Visibility_Lambda([this]() { return Rows.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
            .Text_Lambda([this]() { return GetState() ? LOCTEXT("NoActions", "This state has no Actions.")
                : LOCTEXT("SelectState", "Select a State to view its Actions."); })
        ]
        + SVerticalBox::Slot().FillHeight(1)
        [
            SAssignNew(ListView, SListView<FItem>)
            .ListItemsSource(&Rows)
            .SelectionMode(ESelectionMode::Multi)
            .OnGenerateRow(this, &ThisClass::MakeRow)
            .OnSelectionChanged(this, &ThisClass::SelectionChanged)
            .OnMouseButtonDoubleClick(this, &ThisClass::OpenAction)
        ]
    ];
    Refresh();
}

TSharedRef<SWidget> SGAEActionsPanel::MakeClassPicker()
{
    FClassViewerInitializationOptions Options;
    Options.Mode = EClassViewerMode::ClassPicker;
    Options.DisplayMode = EClassViewerDisplayMode::TreeView;
    Options.bShowUnloadedBlueprints = true;
    Options.bAllowViewOptions = true;
    Options.ClassFilters.Add(MakeShared<FGAEActionClassFilter>());
    return SNew(SBox).WidthOverride(340).HeightOverride(360)
        [FModuleManager::LoadModuleChecked<FClassViewerModule>(TEXT("ClassViewer")).CreateClassViewer(
            Options, FOnClassPicked::CreateSP(this, &ThisClass::AddAction))];
}

TSharedRef<ITableRow> SGAEActionsPanel::MakeRow(FItem Item, const TSharedRef<STableViewBase>& Owner)
{
    return SNew(STableRow<FItem>, Owner)
        .OnDragDetected_Lambda([this, Item](const FGeometry& Geometry, const FPointerEvent& Event)
        {
            if (CanEdit() && Item.IsValid() && Event.IsMouseButtonDown(EKeys::LeftMouseButton))
            {
                return FReply::Handled().BeginDragDrop(FGAEActionDrag::Create(*Item.Get()));
            }
            return FReply::Unhandled();
        })
        .OnCanAcceptDrop_Lambda([this](const FDragDropEvent& Event, EItemDropZone Zone, FItem Target)
        {
            const TSharedPtr<FGAEActionDrag> Drag = Event.GetOperationAs<FGAEActionDrag>();
            return CanEdit() && Drag && Drag->Item.IsValid() && Drag->Item != Target && Rows.Contains(Drag->Item)
                ? TOptional<EItemDropZone>(Zone == EItemDropZone::BelowItem ? Zone : EItemDropZone::AboveItem)
                : TOptional<EItemDropZone>();
        })
        .OnAcceptDrop(this, &ThisClass::DropAction)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5, 2)
            [SNew(STextBlock).Text(LOCTEXT("DragHandle", "⋮⋮")).ToolTipText(LOCTEXT("DragHelp", "Drag to reorder"))]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5, 2)
            [
                SNew(SCheckBox)
                .IsEnabled(this, &ThisClass::CanEdit)
                .IsChecked_Lambda([Item] { return Item.IsValid() && Item->bEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                .OnCheckStateChanged_Lambda([this, Item](ECheckBoxState State)
                {
                    if (CanEdit() && Item.IsValid())
                    {
                        const FScopedTransaction Transaction(LOCTEXT("EnableAction", "Toggle State Action"));
                        GetState()->Modify();
                        Item->Modify();
                        Item->bEnabled = State == ECheckBoxState::Checked;
                        MarkChanged();
                    }
                })
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(3, 2)
            [
                SNew(SImage).Image(Item.IsValid() ? FSlateIconFinder::FindIconForClass(Item->GetClass()).GetSmallIcon()
                    : FAppStyle::GetBrush(TEXT("ClassIcon.Object")))
            ]
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(4, 2)
            [
                SNew(STextBlock)
                .Text_Lambda([Item] { return ActionName(Item.Get()); })
                .ToolTipText_Lambda([Item] { return Item.IsValid() ? Item->GetClass()->GetToolTipText() : FText(); })
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 2)
            [
                SNew(STextBlock).Text_Lambda([Item]
                {
                    if (!Item.IsValid())
                    {
                        return FText();
                    }
                    FString Flags;
                    if (Item->bRunOnServer) { Flags += TEXT(" S"); }
                    if (Item->bRunOnClient) { Flags += TEXT(" C"); }
                    if (Item->bTick) { Flags += TEXT(" Tick"); }
                    return FText::FromString(Flags);
                })
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 2)
            [
                SNew(STextBlock).Text_Lambda([this, Item]
                {
                    const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin();
                    const UGAEGameplayAbility* Debug = Pinned ? Pinned->GetDebugAbility() : nullptr;
                    const auto* Definition = Debug ? Debug->GetStateMachineDefinition() : nullptr;
                    const int32 Index = Debug ? Debug->GetCurrentStateIndex() : INDEX_NONE;
                    if (!Item.IsValid() || !Definition || !Definition->States.IsValidIndex(Index) ||
                        !GetState() || Definition->States[Index].Id != GetState()->NodeGuid)
                    {
                        return FText();
                    }
                    const EGAEResult Result = Debug->GetStateMachineInstance().GetActionResult(Item->Id);
                    if (Result != EGAEResult::Any)
                    {
                        return StaticEnum<EGAEResult>()->GetDisplayNameTextByValue(static_cast<int64>(Result));
                    }
                    return Debug->GetStateMachineInstance().IsActionRunning(Item->Id)
                        ? LOCTEXT("Running", "Running") : LOCTEXT("Skipped", "Skipped");
                })
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 2)
            [
                SNew(SImage).Image(FAppStyle::GetBrush(TEXT("Icons.Warning")))
                .ToolTipText(LOCTEXT("ActionIssue", "Check the Action ID, execution sides and condition rows."))
                .Visibility_Lambda([Item]()
                {
                    const bool bInvalid = Item.IsValid() && (!Item->Id.IsValid() || (!Item->bRunOnServer && !Item->bRunOnClient) ||
                        Item->ExecutionConditions.Rows.ContainsByPredicate([](const FGAEConditionRow& Row) { return !Row.Condition; }));
                    return bInvalid ? EVisibility::Visible : EVisibility::Collapsed;
                })
            ]
        ];
}

void SGAEActionsPanel::Refresh()
{
    TArray<FItem> NewRows;
    if (const UGAEGraphNode_State* State = GetState())
    {
        for (UGAEAction* Action : State->State.Actions)
        {
            if (Action)
            {
                NewRows.Add(Action);
            }
        }
    }
    if (Rows != NewRows)
    {
        Rows = MoveTemp(NewRows);
        ListView->RequestListRefresh();
    }
}

UGAEGraphNode_State* SGAEActionsPanel::GetState() const
{
    const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin();
    return Pinned ? Pinned->GetActionState() : nullptr;
}

bool SGAEActionsPanel::CanEdit() const
{
    const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin();
    return Pinned && Pinned->CanEditActions();
}

bool SGAEActionsPanel::HasSelection() const
{
    return ListView && ListView->GetNumItemsSelected() > 0;
}

void SGAEActionsPanel::AddAction(UClass* Class)
{
    if (!CanEdit() || !FGAEActionClassFilter::Allows(Class))
    {
        return;
    }
    const FScopedTransaction Transaction(LOCTEXT("AddAction", "Add State Action"));
    UGAEGraphNode_State* State = GetState();
    State->Modify();
    UGAEAction* Action = NewObject<UGAEAction>(State, Class, NAME_None, RF_Transactional);
    Action->Id = FGuid::NewGuid();
    State->State.Actions.Add(Action);
    AddMenu->SetIsOpen(false);
    MarkChanged();
    ListView->SetSelection(Action);
}

void SGAEActionsPanel::SelectionChanged(FItem Item, ESelectInfo::Type Type)
{
    if (const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin())
    {
        TArray<UObject*> Objects;
        for (const FItem& Selected : ListView->GetSelectedItems())
        {
            if (Selected.IsValid() && Rows.Contains(Selected))
            {
                Objects.Add(Selected.Get());
            }
        }
        Pinned->SelectActions(Objects);
    }
}

void SGAEActionsPanel::OpenAction(FItem Item)
{
    if (Item.IsValid())
    {
        UClass* Class = Item->GetClass();
        if (UObject* Asset = Class->ClassGeneratedBy)
        {
            GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
        }
        else
        {
            FSourceCodeNavigation::NavigateToClass(Class);
        }
    }
}

void SGAEActionsPanel::MarkChanged()
{
    if (const TSharedPtr<FGAEAbilityBlueprintEditor> Pinned = Editor.Pin())
    {
        Pinned->MachineChanged();
    }
}

FReply SGAEActionsPanel::DeleteActions()
{
    if (CanEdit() && HasSelection())
    {
        const FScopedTransaction Transaction(LOCTEXT("DeleteActions", "Delete State Actions"));
        UGAEGraphNode_State* State = GetState();
        State->Modify();
        const TArray<FItem> Selected = ListView->GetSelectedItems();
        ListView->ClearSelection();
        State->State.Actions.RemoveAll([&Selected](UGAEAction* Action) { return Selected.Contains(Action); });
        MarkChanged();
    }
    return FReply::Handled();
}

FReply SGAEActionsPanel::CopyActions()
{
    if (HasSelection())
    {
        const TArray<FItem> Selected = ListView->GetSelectedItems();
        FStringOutputDevice Content;
        Content += ClipboardPrefix;
        FExportObjectInnerContext ExportContext;
        for (const FItem& Row : Rows)
        {
            if (Row.IsValid() && Selected.Contains(Row))
            {
                UExporter::ExportToOutputDevice(&ExportContext, Row.Get(), nullptr, Content, TEXT("copy"),
                    0, PPF_Copy | PPF_ExportsNotFullyQualified, false, Row->GetOuter());
            }
        }
        FPlatformApplicationMisc::ClipboardCopy(*Content);
    }
    return FReply::Handled();
}

FReply SGAEActionsPanel::PasteActions()
{
    FString Content;
    FPlatformApplicationMisc::ClipboardPaste(Content);
    if (CanEdit() && Content.RemoveFromStart(ClipboardPrefix))
    {
        UGAEGraphNode_State& State = *GetState();
        FGAEActionTextFactory Factory(State);
        if (Factory.CanCreateObjectsFromText(Content))
        {
            const FScopedTransaction Transaction(LOCTEXT("Paste", "Paste State Actions"));
            State.Modify();
            Factory.ProcessBuffer(&State, RF_Transactional, Content);
            State.State.Actions.Append(Factory.Imported);
            MarkChanged();
        }
    }
    return FReply::Handled();
}

FReply SGAEActionsPanel::DuplicateActions()
{
    if (CanEdit() && HasSelection())
    {
        const FScopedTransaction Transaction(LOCTEXT("DuplicateActions", "Duplicate State Actions"));
        UGAEGraphNode_State& State = *GetState();
        State.Modify();
        const TArray<FItem> Selected = ListView->GetSelectedItems();
        for (const FItem& Row : Rows)
        {
            if (Row.IsValid() && Selected.Contains(Row))
            {
                UGAEAction* Copy = DuplicateObject<UGAEAction>(Row.Get(), &State);
                Copy->SetFlags(RF_Transactional);
                Copy->Id = FGuid::NewGuid();
                State.State.Actions.Add(Copy);
            }
        }
        MarkChanged();
    }
    return FReply::Handled();
}

FReply SGAEActionsPanel::MoveActions(int32 Offset)
{
    if (CanEdit() && HasSelection())
    {
        const FScopedTransaction Transaction(LOCTEXT("MoveActions", "Reorder State Actions"));
        UGAEGraphNode_State& State = *GetState();
        State.Modify();
        const TArray<FItem> Selected = ListView->GetSelectedItems();
        TArray<TObjectPtr<UGAEAction>>& Actions = State.State.Actions;
        for (int32 Step = 0; Step < Actions.Num(); ++Step)
        {
            const int32 From = Offset < 0 ? Step : Actions.Num() - 1 - Step;
            const int32 To = From + Offset;
            if (Actions.IsValidIndex(To) && Selected.Contains(Actions[From].Get()) && !Selected.Contains(Actions[To].Get()))
            {
                MoveAction(Actions, From, To);
            }
        }
        MarkChanged();
    }
    return FReply::Handled();
}

FReply SGAEActionsPanel::DropAction(const FDragDropEvent& Event, EItemDropZone Zone, FItem Target)
{
    const TSharedPtr<FGAEActionDrag> Drag = Event.GetOperationAs<FGAEActionDrag>();
    if (!CanEdit() || !Drag || !Drag->Item.IsValid() || !Target.IsValid())
    {
        return FReply::Unhandled();
    }

    UGAEGraphNode_State& State = *GetState();
    TArray<TObjectPtr<UGAEAction>>& Actions = State.State.Actions;
    const int32 From = Actions.IndexOfByKey(Drag->Item.Get());
    const int32 TargetIndex = Actions.IndexOfByKey(Target.Get());
    if (From == INDEX_NONE || TargetIndex == INDEX_NONE)
    {
        return FReply::Unhandled();
    }
    const FScopedTransaction Transaction(LOCTEXT("MoveActions", "Reorder State Actions"));
    State.Modify();
    const int32 Insertion = TargetIndex + (Zone == EItemDropZone::BelowItem ? 1 : 0);
    MoveAction(Actions, From, Insertion - (From < Insertion ? 1 : 0));
    MarkChanged();
    return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
