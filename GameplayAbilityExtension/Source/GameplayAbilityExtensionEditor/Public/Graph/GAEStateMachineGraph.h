#pragma once

#include "Core/GAEStateMachineDefinition.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphSchema.h"
#include "GAEStateMachineGraph.generated.h"

class UGAEAbilityBlueprint;

UCLASS()
class GAMEPLAYABILITYEXTENSIONEDITOR_API UGAEStateMachineGraph : public UEdGraph
{
    GENERATED_BODY()
public:
    static UGAEStateMachineGraph* Create(UGAEAbilityBlueprint& Blueprint);
    UGAEAbilityBlueprint* GetAbilityBlueprint() const;
    void MarkChanged();
    virtual bool IsEditorOnly() const override { return true; }
};

UCLASS(Abstract)
class GAMEPLAYABILITYEXTENSIONEDITOR_API UGAEGraphNode : public UEdGraphNode
{
    GENERATED_BODY()
public:
    virtual void AllocateDefaultPins() override;
    virtual void NodeConnectionListChanged() override;
    virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
    virtual void GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override;
    virtual bool CanCreateUnderSpecifiedSchema(const UEdGraphSchema* Schema) const override;

    FText GetCompilerDiagnostic() const;

    UEdGraphPin* Input() const { return FindPin(TEXT("In"), EGPD_Input); }
    UEdGraphPin* Output() const { return FindPin(TEXT("Out"), EGPD_Output); }
    void UpdateBlueprint();
};

UCLASS()
class GAMEPLAYABILITYEXTENSIONEDITOR_API UGAEGraphNode_Entry : public UGAEGraphNode
{
    GENERATED_BODY()
public:
    virtual void AllocateDefaultPins() override;
    virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override;
    virtual bool CanUserDeleteNode() const override { return false; }
    virtual bool CanDuplicateNode() const override { return false; }
};

UCLASS()
class UGAEGraphNode_AnyState : public UGAEGraphNode
{
    GENERATED_BODY()
public:
    virtual void AllocateDefaultPins() override;
    virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override;
    virtual bool CanDuplicateNode() const override { return false; }
};

UCLASS()
class GAMEPLAYABILITYEXTENSIONEDITOR_API UGAEGraphNode_State : public UGAEGraphNode
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="State", meta=(ShowOnlyInnerProperties))
    FGAEStateDef State;

    virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override;
    virtual bool GetCanRenameNode() const override { return true; }
    virtual void OnRenameNode(const FString& NewName) override;
};

UCLASS()
class GAMEPLAYABILITYEXTENSIONEDITOR_API UGAEGraphNode_Exit : public UGAEGraphNode
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Exit")
    FName ExitName = TEXT("Exit");

    UPROPERTY(EditAnywhere, Category="Exit")
    bool bSucceeded = true;

    virtual void AllocateDefaultPins() override;
    virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override;
    virtual bool GetCanRenameNode() const override { return true; }
    virtual void OnRenameNode(const FString& NewName) override;
};

UCLASS()
class GAMEPLAYABILITYEXTENSIONEDITOR_API UGAEGraphNode_Transition : public UGAEGraphNode
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Transition")
    FName TransitionName;

    UPROPERTY(EditAnywhere, Category="Transition", meta=(ShowOnlyInnerProperties))
    FGAETransitionDef Transition;

    virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override;
    virtual bool GetCanRenameNode() const override { return true; }
    virtual void OnRenameNode(const FString& NewName) override;
    virtual void PinConnectionListChanged(UEdGraphPin* Pin) override;
    virtual void NodeConnectionListChanged() override;
    UGAEGraphNode* Source() const;
    UGAEGraphNode* Target() const;
};

UCLASS()
class UGAEStateMachineSchema : public UEdGraphSchema
{
    GENERATED_BODY()
public:
    virtual void CreateDefaultNodesForGraph(UEdGraph& Graph) const override;
    virtual void GetGraphContextActions(FGraphContextMenuBuilder& Menu) const override;
    virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;
    virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;
    virtual bool TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const override;
    virtual bool CreateAutomaticConversionNodeAndConnections(UEdGraphPin* A, UEdGraphPin* B) const override;
    virtual FConnectionDrawingPolicy* CreateConnectionDrawingPolicy(int32 BackLayer, int32 FrontLayer,
        float Zoom, const FSlateRect& Clip, FSlateWindowElementList& Elements, UEdGraph* Graph) const override;
};
