#include "Customization/GAEDetails.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Graph/GAEStateMachineGraph.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailCustomization.h"
#include "IPropertyTypeCustomization.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Transitions/GAEBuiltinTriggers.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"

#define LOCTEXT_NAMESPACE "GAEDetails"

namespace
{
const FName ExpressionTypeName(TEXT("GAEConditionExpression"));
const FName ActionFinishedClassName(TEXT("GAETrigger_ActionFinished"));
const FName GameplayMessageClassName(TEXT("GAETrigger_GameplayMessage"));

FText Preview(const TSharedRef<IPropertyHandle>& Handle)
{
    TArray<void*> Raw;
    Handle->AccessRawData(Raw);
    if (Raw.Num() != 1 || !Raw[0])
    {
        return LOCTEXT("Multiple", "Multiple values");
    }
    const auto& Expression = *static_cast<const FGAEConditionExpression*>(Raw[0]);
    if (Expression.Rows.IsEmpty())
    {
        return LOCTEXT("Always", "Always true");
    }

    FString Text;
    int32 Depth = 0;
    for (int32 Index = 0; Index < Expression.Rows.Num(); ++Index)
    {
        const FGAEConditionRow& Row = Expression.Rows[Index];
        const int32 NextDepth = Expression.GetEffectiveIndent(Index, Depth);
        while (Depth > NextDepth)
        {
            Text += TEXT(")");
            --Depth;
        }
        if (Index != 0)
        {
            Text += Row.Operand == EGAEOperand::And ? TEXT(" AND ") : TEXT(" OR ");
        }
        while (Depth < NextDepth)
        {
            Text += TEXT("(");
            ++Depth;
        }
        if (Row.bInvert)
        {
            Text += TEXT("NOT ");
        }
        Text += Row.Condition ? Row.Condition->GetClass()->GetDisplayNameText().ToString() : TEXT("?");
    }
    for (; Depth > 0; --Depth)
    {
        Text += TEXT(")");
    }
    return FText::FromString(Text);
}

FReply ChangeIndent(const TSharedPtr<IPropertyHandle>& Array, const TSharedPtr<IPropertyHandle>& Indent, int32 Row, int32 Offset)
{
    int32 Depth = 0;
    int32 Previous = 0;
    if (Row > 0 && Indent->GetValue(Depth) == FPropertyAccess::Success)
    {
        const TSharedPtr<IPropertyHandle> PreviousRow = Array->GetChildHandle(Row - 1);
        if (PreviousRow)
        {
            PreviousRow->GetChildHandle(GET_MEMBER_NAME_CHECKED(FGAEConditionRow, Indent))->GetValue(Previous);
        }
        Indent->SetValue(FMath::Clamp(Depth + Offset, 0, FMath::Clamp(Previous, 0, FGAEConditionExpression::MaxIndent - 1) + 1));
    }
    return FReply::Handled();
}

class FGAEConditionExpressionDetails final : public IPropertyTypeCustomization
{
public:
    static TSharedRef<IPropertyTypeCustomization> Make() { return MakeShared<FGAEConditionExpressionDetails>(); }

    virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Header,
        IPropertyTypeCustomizationUtils& Utils) override
    {
        Header.NameContent()[Handle->CreatePropertyNameWidget()]
            .ValueContent().MinDesiredWidth(150)
            [SNew(STextBlock).Text_Lambda([Handle]() { return Preview(Handle); }).AutoWrapText(true)];
    }

    virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder,
        IPropertyTypeCustomizationUtils& Utils) override
    {
        const TSharedRef<IPropertyHandle> Array = Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FGAEConditionExpression, Rows)).ToSharedRef();
        const TSharedRef<FDetailArrayBuilder> Rows = MakeShared<FDetailArrayBuilder>(Array);
        Rows->OnGenerateArrayElementWidget(FOnGenerateArrayElementWidget::CreateLambda(
            [Array](TSharedRef<IPropertyHandle> Row, int32 Index, IDetailChildrenBuilder& Children)
        {
            const TSharedPtr<IPropertyHandle> Operand = Row->GetChildHandle(GET_MEMBER_NAME_CHECKED(FGAEConditionRow, Operand));
            const TSharedPtr<IPropertyHandle> Indent = Row->GetChildHandle(GET_MEMBER_NAME_CHECKED(FGAEConditionRow, Indent));
            IDetailPropertyRow& Element = Children.AddProperty(Row);
            Element.CustomWidget(true)
                .NameContent()[Row->CreatePropertyNameWidget()]
                .ValueContent().MinDesiredWidth(190)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().Padding(2)
                    [
                        SNew(SButton).Text(LOCTEXT("LessIndent", "←")).IsEnabled(Index > 0)
                        .ToolTipText(LOCTEXT("LessIndentTip", "Decrease condition indentation"))
                        .OnClicked_Lambda([Array, Indent, Index]() { return ChangeIndent(Array, Indent, Index, -1); })
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(2)
                    [
                        SNew(SButton).Text(LOCTEXT("MoreIndent", "→")).IsEnabled(Index > 0)
                        .ToolTipText(LOCTEXT("MoreIndentTip", "Increase condition indentation"))
                        .OnClicked_Lambda([Array, Indent, Index]() { return ChangeIndent(Array, Indent, Index, 1); })
                    ]
                    + SHorizontalBox::Slot().FillWidth(1).Padding(2)
                    [
                        Index > 0 && Operand ? Operand->CreatePropertyValueWidget() : SNullWidget::NullWidget
                    ]
                ];
        }));
        Builder.AddCustomBuilder(Rows);
    }
};

const UGAEGraphNode_State* SourceState(const UGAETrigger_ActionFinished* Trigger)
{
    const UGAEGraphNode_Transition* Edge = Trigger ? Trigger->GetTypedOuter<UGAEGraphNode_Transition>() : nullptr;
    return Edge ? Cast<UGAEGraphNode_State>(Edge->Source()) : nullptr;
}

class FGAEActionFinishedDetails final : public IDetailCustomization
{
public:
    static TSharedRef<IDetailCustomization> Make() { return MakeShared<FGAEActionFinishedDetails>(); }

    virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
    {
        const TSharedRef<IPropertyHandle> Id = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UGAETrigger_ActionFinished, ActionId));
        TArray<TWeakObjectPtr<UObject>> Objects;
        Builder.GetObjectsBeingCustomized(Objects);
        if (Objects.Num() != 1)
        {
            return;
        }
        const TWeakObjectPtr<UGAETrigger_ActionFinished> Trigger = Cast<UGAETrigger_ActionFinished>(Objects[0].Get());
        if (!SourceState(Trigger.Get()))
        {
            return;
        }
        Builder.HideProperty(Id);
        Builder.EditCategory(TEXT("Configuration")).AddCustomRow(LOCTEXT("Action", "Action"))
            .NameContent()[Id->CreatePropertyNameWidget(LOCTEXT("Action", "Action"))]
            .ValueContent().MinDesiredWidth(160)
            [
                SNew(SComboButton)
                .OnGetMenuContent_Lambda([Id, Trigger]()
                {
                    FMenuBuilder Menu(true, nullptr);
                    if (const UGAEGraphNode_State* State = SourceState(Trigger.Get()))
                    {
                        for (const UGAEAction* Action : State->State.Actions)
                        {
                            if (!Action)
                            {
                                continue;
                            }
                            const FGuid Guid = Action->Id;
                            const FText Label = Action->DisplayName.IsEmpty() ? Action->GetClass()->GetDisplayNameText() : Action->DisplayName;
                            Menu.AddMenuEntry(Label, FText(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([Id, Guid]()
                            {
                                Id->SetValueFromFormattedString(Guid.ToString());
                            })));
                        }
                    }
                    return Menu.MakeWidget();
                })
                .ButtonContent()
                [
                    SNew(STextBlock).Text_Lambda([Trigger]()
                    {
                        const UGAETrigger_ActionFinished* Value = Trigger.Get();
                        if (const UGAEGraphNode_State* State = SourceState(Value))
                        {
                            for (const UGAEAction* Action : State->State.Actions)
                            {
                                if (Action && Action->Id == Value->ActionId)
                                {
                                    return Action->DisplayName.IsEmpty() ? Action->GetClass()->GetDisplayNameText() : Action->DisplayName;
                                }
                            }
                        }
                        return LOCTEXT("ChooseAction", "Choose source Action");
                    })
                ]
            ];
    }
};

class FGAEGameplayMessageDetails final : public IDetailCustomization
{
public:
    static TSharedRef<IDetailCustomization> Make() { return MakeShared<FGAEGameplayMessageDetails>(); }

    virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
    {
        const TSharedRef<IPropertyHandle> Field = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UGAETrigger_GameplayMessage, SourceField));
        TArray<TWeakObjectPtr<UObject>> Objects;
        Builder.GetObjectsBeingCustomized(Objects);
        if (Objects.Num() != 1)
        {
            return;
        }
        const TWeakObjectPtr<UGAETrigger_GameplayMessage> Trigger = Cast<UGAETrigger_GameplayMessage>(Objects[0].Get());
        Builder.HideProperty(Field);
        Builder.EditCategory(TEXT("Configuration")).AddCustomRow(LOCTEXT("SourceField", "Source Field"))
            .NameContent()[Field->CreatePropertyNameWidget()]
            .ValueContent().MinDesiredWidth(160)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)
                [Field->CreatePropertyValueWidget()]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SComboButton)
                    .IsEnabled_Lambda([Trigger]() { return Trigger.IsValid() && Trigger->MessageType != nullptr; })
                    .OnGetMenuContent_Lambda([Field, Trigger]()
                    {
                        FMenuBuilder Menu(true, nullptr);
                        if (Trigger.IsValid() && Trigger->MessageType)
                        {
                            for (TFieldIterator<FObjectPropertyBase> It(Trigger->MessageType); It; ++It)
                            {
                                const FName Name = It->GetFName();
                                Menu.AddMenuEntry(FText::FromName(Name), FText(), FSlateIcon(),
                                    FUIAction(FExecuteAction::CreateLambda([Field, Name]() { Field->SetValue(Name); })));
                            }
                        }
                        return Menu.MakeWidget();
                    })
                ]
            ];
    }
};
}

void RegisterGAEDetails(FPropertyEditorModule& Properties)
{
    Properties.RegisterCustomPropertyTypeLayout(ExpressionTypeName,
        FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FGAEConditionExpressionDetails::Make));
    Properties.RegisterCustomClassLayout(ActionFinishedClassName,
        FOnGetDetailCustomizationInstance::CreateStatic(&FGAEActionFinishedDetails::Make));
    Properties.RegisterCustomClassLayout(GameplayMessageClassName,
        FOnGetDetailCustomizationInstance::CreateStatic(&FGAEGameplayMessageDetails::Make));
}

void UnregisterGAEDetails(FPropertyEditorModule& Properties)
{
    Properties.UnregisterCustomPropertyTypeLayout(ExpressionTypeName);
    Properties.UnregisterCustomClassLayout(ActionFinishedClassName);
    Properties.UnregisterCustomClassLayout(GameplayMessageClassName);
}

#undef LOCTEXT_NAMESPACE
