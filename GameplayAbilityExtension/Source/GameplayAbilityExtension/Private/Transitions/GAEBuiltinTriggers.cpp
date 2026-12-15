#include "Transitions/GAEBuiltinTriggers.h"

#include "GameFramework/Actor.h"
#include "UObject/UnrealType.h"

TArray<FGAEEventInterest> UGAETrigger_StateCompleted::GetInterests_Implementation() const
{
    return {{EGAEEventSource::StateCompleted}};
}

bool UGAETrigger_StateCompleted::Matches_Implementation(const FGAEExecutionContext& Context) const
{
    return Context.Event.Source == EGAEEventSource::StateCompleted &&
        (Result == EGAEResult::Any || Result == Context.Event.Result);
}

TArray<FGAEEventInterest> UGAETrigger_ActionFinished::GetInterests_Implementation() const
{
    return {{EGAEEventSource::ActionFinished}};
}

bool UGAETrigger_ActionFinished::Matches_Implementation(const FGAEExecutionContext& Context) const
{
    return Context.Event.Source == EGAEEventSource::ActionFinished && Context.Event.ActionId == ActionId &&
        (Result == EGAEResult::Any || Result == Context.Event.Result);
}

TArray<FGAEEventInterest> UGAETrigger_GameplayEvent::GetInterests_Implementation() const
{
    return Tag.IsValid() ? TArray<FGAEEventInterest>{{EGAEEventSource::GameplayEvent, Tag, bMatchChildren}}
        : TArray<FGAEEventInterest>();
}

TArray<FGAEEventInterest> UGAETrigger_GameplayMessage::GetInterests_Implementation() const
{
    return Channel.IsValid() ? TArray<FGAEEventInterest>{{EGAEEventSource::GameplayMessage, Channel, bMatchChildren}}
        : TArray<FGAEEventInterest>();
}

bool UGAETrigger_GameplayMessage::Matches_Implementation(const FGAEExecutionContext& Context) const
{
    const UScriptStruct* Type = Context.Event.Payload.GetScriptStruct();
    return Type && (!MessageType || Type->IsChildOf(MessageType)) &&
        Super::Matches_Implementation(Context) && MatchesSource(Context);
}

bool UGAETrigger_GameplayMessage::MatchesSource_Implementation(const FGAEExecutionContext& Context) const
{
    if (Filter == EGAEMessageFilter::Any)
    {
        return true;
    }
    if (Filter == EGAEMessageFilter::Custom || !Context.Avatar || !Context.Event.Payload.IsValid())
    {
        return false;
    }

    const FName Field = SourceField.IsNone() ? FName(Filter == EGAEMessageFilter::Instigator ? TEXT("Instigator") : TEXT("Target"))
        : SourceField;
    const FObjectPropertyBase* Object = FindFProperty<FObjectPropertyBase>(Context.Event.Payload.GetScriptStruct(), Field);
    return Object && Object->GetObjectPropertyValue_InContainer(Context.Event.Payload.GetMemory()) == Context.Avatar;
}

TArray<FGAEEventInterest> UGAETrigger_Input::GetInterests_Implementation() const
{
    return {{bPressed ? EGAEEventSource::InputPressed : EGAEEventSource::InputReleased}};
}

TArray<FGAEEventInterest> UGAETrigger_TagChanged::GetInterests_Implementation() const
{
    return Tag.IsValid() ? TArray<FGAEEventInterest>{{bAdded ? EGAEEventSource::TagAdded : EGAEEventSource::TagRemoved, Tag}}
        : TArray<FGAEEventInterest>();
}

TArray<FGAEEventInterest> UGAETrigger_AttributeChanged::GetInterests_Implementation() const
{
    FGAEEventInterest Interest;
    Interest.Source = EGAEEventSource::AttributeChanged;
    Interest.Attribute = Attribute;
    return Attribute.IsValid() ? TArray<FGAEEventInterest>{Interest} : TArray<FGAEEventInterest>();
}

TArray<FGAEEventInterest> UGAETrigger_TimeElapsed::GetInterests_Implementation() const
{
    return {{EGAEEventSource::Timer, FGameplayTag(), false, Seconds}};
}
