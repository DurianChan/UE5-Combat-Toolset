#include "Core/GAECondition.h"

bool UGAECondition::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    return false;
}

int32 FGAEConditionExpression::GetEffectiveIndent(int32 Index, int32 PreviousIndent) const
{
    return Index == 0 ? 0 : FMath::Clamp(Rows[Index].Indent, 0, FMath::Min(MaxIndent, PreviousIndent + 1));
}

bool FGAEConditionExpression::Normalize()
{
    bool bChanged = false;
    int32 Depth = 0;
    for (int32 Index = 0; Index < Rows.Num(); ++Index)
    {
        Depth = GetEffectiveIndent(Index, Depth);
        bChanged |= Rows[Index].Indent != Depth;
        Rows[Index].Indent = Depth;
    }
    return bChanged;
}

bool FGAEConditionExpression::Evaluate(const FGAEExecutionContext& Context) const
{
    if (Rows.IsEmpty())
    {
        return true;
    }

    struct FGroup
    {
        EGAEOperand Join = EGAEOperand::And;
        bool bValue = false;
        bool bHasValue = false;
        bool bSkip = false;

        bool CanShortCircuit(EGAEOperand Operand) const
        {
            return bSkip || (bHasValue && (Operand == EGAEOperand::Or ? bValue : !bValue));
        }

        void Add(EGAEOperand Operand, bool bNext)
        {
            bValue = !bHasValue ? bNext : Operand == EGAEOperand::And ? bValue && bNext : bValue || bNext;
            bHasValue = true;
        }
    };

    FGroup Groups[MaxIndent + 1];
    int32 Depth = 0;
    for (int32 Index = 0; Index < Rows.Num(); ++Index)
    {
        const FGAEConditionRow& Row = Rows[Index];
        const int32 RowDepth = GetEffectiveIndent(Index, Depth);
        const bool bOpenGroup = RowDepth > Depth;
        if (bOpenGroup)
        {
            Groups[RowDepth] = { Row.Operand, false, false, Groups[Depth].CanShortCircuit(Row.Operand) };
            Depth = RowDepth;
        }
        while (Depth > RowDepth)
        {
            const FGroup Closed = Groups[Depth--];
            if (!Closed.bSkip)
            {
                Groups[Depth].Add(Closed.Join, Closed.bValue);
            }
        }
        FGroup& Group = Groups[Depth];
        if (!Group.CanShortCircuit(Row.Operand))
        {
            const bool bValue = Row.Condition && (Row.Condition->Evaluate(Context) != Row.bInvert);
            Group.Add(Row.Operand, bValue);
        }
    }
    while (Depth > 0)
    {
        const FGroup Closed = Groups[Depth--];
        if (!Closed.bSkip)
        {
            Groups[Depth].Add(Closed.Join, Closed.bValue);
        }
    }
    return Groups[0].bValue;
}
