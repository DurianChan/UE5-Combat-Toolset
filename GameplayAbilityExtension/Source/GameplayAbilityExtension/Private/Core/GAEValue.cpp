#include "Core/GAEValue.h"

#include "Ability/GAEGameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "UObject/UnrealType.h"

bool FGAEFloatValue::Resolve(const FGAEExecutionContext& Context, double& OutValue) const
{
    switch (Source)
    {
    case EGAEValueSource::Constant:
        OutValue = Constant;
        return true;
    case EGAEValueSource::AbilityVariable:
        return Context.Ability && ReadNumeric(Context.Ability->GetClass(), Context.Ability, Field, OutValue);
    case EGAEValueSource::EventPayload:
        if (Context.Event.Payload.IsValid())
        {
            return ReadNumeric(Context.Event.Payload.GetScriptStruct(), Context.Event.Payload.GetMemory(), Field, OutValue);
        }
        return Context.Event.bHasGameplayEvent && ReadNumeric(FGameplayEventData::StaticStruct(), &Context.Event.GameplayEvent, Field, OutValue);
    case EGAEValueSource::Attribute:
        if (Context.ASC && Attribute.IsValid())
        {
            bool bFound = false;
            OutValue = Context.ASC->GetGameplayAttributeValue(Attribute, bFound);
            return bFound;
        }
        return false;
    }
    return false;
}

bool FGAEFloatValue::ReadNumeric(const UStruct* Type, const void* Container, FName Field, double& OutValue)
{
    const FProperty* Property = Type ? FindFProperty<FProperty>(Type, Field) : nullptr;
    if (const FNumericProperty* Number = CastField<FNumericProperty>(Property))
    {
        const void* Address = Number->ContainerPtrToValuePtr<void>(Container);
        const bool bUnsigned = Number->IsA<FByteProperty>() || Number->IsA<FUInt16Property>() ||
            Number->IsA<FUInt32Property>() || Number->IsA<FUInt64Property>();
        OutValue = Number->IsFloatingPoint() ? Number->GetFloatingPointPropertyValue(Address)
            : bUnsigned ? static_cast<double>(Number->GetUnsignedIntPropertyValue(Address))
            : static_cast<double>(Number->GetSignedIntPropertyValue(Address));
        return true;
    }
    if (const FBoolProperty* Boolean = CastField<FBoolProperty>(Property))
    {
        OutValue = Boolean->GetPropertyValue_InContainer(Container);
        return true;
    }
    return false;
}
