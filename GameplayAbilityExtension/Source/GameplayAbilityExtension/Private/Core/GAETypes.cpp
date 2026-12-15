#include "Core/GAETypes.h"

#include "Ability/GAEGameplayAbility.h"
#include "Transitions/GAETransitionTrigger.h"

bool FGAEEventInterest::Matches(const FGAEEvent& Event) const
{
    if (Source != Event.Source)
    {
        return false;
    }
    if (Source == EGAEEventSource::Timer)
    {
        return Seconds == Event.Seconds;
    }
    if (Source == EGAEEventSource::AttributeChanged)
    {
        const FGAEAttributeChangedPayload* Change = Event.Payload.GetPtr<FGAEAttributeChangedPayload>();
        return Change && Attribute.IsValid() && Attribute == Change->Attribute;
    }
    return !Tag.IsValid() || (bMatchChildren ? Event.Tag.MatchesTag(Tag) : Event.Tag == Tag);
}

const FGameplayAbilityActorInfo* FGAEExecutionContext::GetActorInfo() const
{
    return Ability ? Ability->GetCurrentActorInfo() : nullptr;
}

TArray<FGAEEventInterest> UGAETransitionTrigger::GetInterests_Implementation() const
{
    return {};
}

bool UGAETransitionTrigger::Matches_Implementation(const FGAEExecutionContext& Context) const
{
    return GetInterests().ContainsByPredicate([&Context](const FGAEEventInterest& Interest)
    {
        return Interest.Matches(Context.Event);
    });
}
