#pragma once

#include "NodeFactory.h"

class FGAEAbilityBlueprintEditor;

class FGAEGraphNodeFactory final : public FGraphNodeFactory
{
public:
    explicit FGAEGraphNodeFactory(TWeakPtr<FGAEAbilityBlueprintEditor> InEditor) : Editor(MoveTemp(InEditor)) {}
    virtual TSharedPtr<SGraphNode> CreateNodeWidget(UEdGraphNode* Node) override;

private:
    TWeakPtr<FGAEAbilityBlueprintEditor> Editor;
};
