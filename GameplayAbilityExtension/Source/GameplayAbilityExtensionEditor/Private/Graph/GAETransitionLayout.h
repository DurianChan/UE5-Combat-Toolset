#pragma once

#include "CoreMinimal.h"

class UGAEGraphNode_Transition;

/** Graph-space layout used by both the wire and the selectable transition marker. */
struct FGAETransitionLayout
{
    TArray<FVector2f, TInlineAllocator<4>> Path;
    FVector2f MarkerCenter = FVector2f::ZeroVector;
    FVector2f Direction = FVector2f(1, 0);

    static FGAETransitionLayout Between(const UGAEGraphNode_Transition* Transition, const FBox2f& Source,
        const FBox2f& Target, float Scale = 1.0f);
};
