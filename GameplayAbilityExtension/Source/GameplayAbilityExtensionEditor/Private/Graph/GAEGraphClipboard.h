#pragma once

#include "CoreMinimal.h"

class UEdGraphNode;
class UGAEStateMachineGraph;

namespace GAEGraphClipboard
{
bool CanCopy(const TSet<UObject*>& Selection);
bool IsClipboardText(const FString& Text);
FString Export(const UGAEStateMachineGraph& Graph, const TSet<UObject*>& Selection);
TSet<UEdGraphNode*> Import(UGAEStateMachineGraph& Graph, const FString& Text, FVector2f Location);
}
