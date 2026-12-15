#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class FGAEAbilityBlueprintEditor;
class UGAEAction;
class UGAEGraphNode_State;

class SGAEActionsPanel final : public SCompoundWidget
{
    using ThisClass = SGAEActionsPanel;
public:
    using FItem = TWeakObjectPtr<UGAEAction>;

    SLATE_BEGIN_ARGS(SGAEActionsPanel) {}
        SLATE_ARGUMENT(TWeakPtr<FGAEAbilityBlueprintEditor>, Editor)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    void Refresh();

private:
    TSharedRef<ITableRow> MakeRow(FItem Item, const TSharedRef<STableViewBase>& Owner);
    TSharedRef<SWidget> MakeClassPicker();
    void AddAction(UClass* Class);
    void SelectionChanged(FItem Item, ESelectInfo::Type Type);
    void OpenAction(FItem Item);
    bool CanEdit() const;
    bool HasSelection() const;
    FReply DeleteActions();
    FReply CopyActions();
    FReply PasteActions();
    FReply DuplicateActions();
    FReply MoveActions(int32 Offset);
    FReply DropAction(const FDragDropEvent& Event, EItemDropZone Zone, FItem Target);
    void MarkChanged();
    UGAEGraphNode_State* GetState() const;

    TWeakPtr<FGAEAbilityBlueprintEditor> Editor;
    TSharedPtr<SListView<FItem>> ListView;
    TSharedPtr<class SComboButton> AddMenu;
    TArray<FItem> Rows;
};
