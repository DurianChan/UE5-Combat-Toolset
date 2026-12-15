#include "Graph/GAETransitionLayout.h"

#include "EdGraph/EdGraphPin.h"
#include "Graph/GAEStateMachineGraph.h"

namespace
{
FVector2f EdgePoint(const FBox2f& Box, FVector2f Origin, FVector2f Direction)
{
    const FVector2f Limits(
        Direction.X >= 0.0f ? Box.Max.X : Box.Min.X,
        Direction.Y >= 0.0f ? Box.Max.Y : Box.Min.Y);
    const float X = FMath::IsNearlyZero(Direction.X) ? MAX_flt : (Limits.X - Origin.X) / Direction.X;
    const float Y = FMath::IsNearlyZero(Direction.Y) ? MAX_flt : (Limits.Y - Origin.Y) / Direction.Y;
    return Origin + Direction * FMath::Min(X, Y);
}
}

FGAETransitionLayout FGAETransitionLayout::Between(const UGAEGraphNode_Transition* Transition,
    const FBox2f& Source, const FBox2f& Target, float Scale)
{
    FGAETransitionLayout Layout;
    const UGAEGraphNode* From = Transition ? Transition->Source() : nullptr;
    const UGAEGraphNode* To = Transition ? Transition->Target() : nullptr;
    int32 Index = 0;
    int32 Count = 0;
    if (From && From->Output())
    {
        for (const UEdGraphPin* Link : From->Output()->LinkedTo)
        {
            const UGAEGraphNode_Transition* Other = Cast<UGAEGraphNode_Transition>(Link->GetOwningNode());
            if (Other && Other->Target() == To)
            {
                if (Other == Transition)
                {
                    Index = Count;
                }
                ++Count;
            }
        }
    }

    const FVector2f FromCenter = Source.GetCenter();
    const FVector2f ToCenter = Target.GetCenter();
    if (From && From == To)
    {
        const float HalfWidth = FMath::Min(28.0f * Scale, Source.GetExtent().X * 0.65f);
        const float Top = Source.Min.Y - (34.0f + Index * 31.0f) * Scale;
        Layout.Path = {{FromCenter.X - HalfWidth, Source.Min.Y}, {FromCenter.X - HalfWidth, Top},
            {FromCenter.X + HalfWidth, Top}, {FromCenter.X + HalfWidth, Source.Min.Y}};
        Layout.MarkerCenter = FVector2f(FromCenter.X, Top - 15.0f * Scale);
        return Layout;
    }

    Layout.Direction = (ToCenter - FromCenter).GetSafeNormal();
    if (Layout.Direction.IsNearlyZero())
    {
        Layout.Direction = FVector2f(1.0f, 0.0f);
    }
    const FVector2f Side(-Layout.Direction.Y, Layout.Direction.X);
    // Keep the marker under horizontal connections and separate opposite directions.
    const FVector2f Lane = Transition ? Side * FMath::Min(5.0f * Scale,
        FMath::Min(Source.GetExtent().GetMin(), Target.GetExtent().GetMin()) * 0.5f) : FVector2f::ZeroVector;
    const FVector2f Start = EdgePoint(Source, FromCenter + Lane, Layout.Direction);
    const FVector2f End = EdgePoint(Target, ToCenter + Lane, -Layout.Direction);
    Layout.Path = {Start, End};

    constexpr float MarkerSpacing = 29.0f;
    const float Gap = FMath::Max(0.0f, FVector2f::DotProduct(End - Start, Layout.Direction));
    const int32 MarkersPerRow = FMath::Max(1, FMath::FloorToInt(Gap / (MarkerSpacing * Scale)));
    const int32 Row = Index / MarkersPerRow;
    const int32 Column = Index % MarkersPerRow;
    const int32 RowCount = FMath::Min(MarkersPerRow, FMath::Max(1, Count - Row * MarkersPerRow));
    Layout.MarkerCenter = (Start + End) * 0.5f
        + Layout.Direction * ((Column - (RowCount - 1) * 0.5f) * MarkerSpacing * Scale)
        + Side * ((16.0f + Row * MarkerSpacing) * Scale);
    return Layout;
}
