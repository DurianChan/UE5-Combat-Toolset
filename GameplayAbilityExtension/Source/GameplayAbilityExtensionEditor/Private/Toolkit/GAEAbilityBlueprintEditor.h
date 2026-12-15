#pragma once

#include "BlueprintEditor.h"

class IDetailsView;
class SBox;
class SGraphEditor;
class UGAEAbilityBlueprint;
class UGAEAction;
class UGAEGraphNode_State;
class UGAEGameplayAbility;
class UEdGraphNode;
class FUICommandList;
struct FPropertyChangedEvent;

class FGAEAbilityBlueprintEditor final : public FBlueprintEditor
{
    using ThisClass = FGAEAbilityBlueprintEditor;
public:
    static const FName StateMachineMode;
    static const FName MachineGraphTab;
    static const FName ActionsTab;
    static const FName MachineDetailsTab;
    static const FName EventLogTab;

    virtual void RegisterApplicationModes(const TArray<UBlueprint*>& Blueprints, bool bDefaults, bool bNewlyCreated) override;
    virtual void JumpToHyperlink(const UObject* ObjectReference, bool bRequestRename) override;
    virtual void Compile() override;
    virtual bool IsInAScriptingMode() const override;
    virtual void PostUndo(bool bSuccess) override;
    virtual void PostRedo(bool bSuccess) override;

    TSharedRef<SWidget> MakeMachineGraph();
    TSharedRef<SWidget> MakeActions();
    TSharedRef<SWidget> MakeDetails();
    TSharedRef<SWidget> MakeEventLog();

    UGAEAbilityBlueprint* GetAbilityBlueprint() const;
    bool CanEditMachine() const;
    bool CanEditActions() const;
    bool IsMachineNodeSelected(const UEdGraphNode* Node) const;
    const UGAEGameplayAbility* GetDebugAbility() const;
    UGAEGraphNode_State* GetActionState() const { return SelectedState.Get(); }
    void SelectActions(const TArray<UObject*>& Actions);
    void MachineChanged();
    void RefreshActions();

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FGAEGraphShortcutsTest;
#endif
    void RebuildGraph();
    void UpdateGraphSelection(const TSet<UObject*>& Selection);
    void ToggleOverride(ECheckBoxState Check);
    FReply FocusMachineGraph(const FGeometry& Geometry, const FPointerEvent& Event);
    bool CanDeleteNodes() const;
    bool CanCopyNodes() const;
    bool CanPasteNodes() const;
    void DeleteNodes();
    void CopyNodes();
    void PasteNodes();
    void AlignSelectedNodesHorizontally();
    UEdGraphNode* GetRenamableNode() const;
    void RenameNode();
    void RefreshAfterUndo();
    FText GetSelectedCompilerDiagnostics() const;
    ECheckBoxState GetOverrideCheck() const;
    EVisibility GetOverrideVisibility() const;

    TWeakPtr<SBox> GraphHost;
    TWeakPtr<SGraphEditor> MachineGraph;
    TSharedPtr<FUICommandList> MachineCommands;
    TWeakPtr<IDetailsView> MachineDetails;
    TWeakPtr<class SGAEActionsPanel> ActionsPanel;
    TWeakObjectPtr<UGAEGraphNode_State> SelectedState;
    TArray<TWeakObjectPtr<UObject>> GraphSelection;
};
