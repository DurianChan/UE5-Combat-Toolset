#pragma once

#include "UObject/Interface.h"
#include "CTInputEventPayloadProvider.generated.h"

struct FGameplayAbilityActorInfo;
struct FGameplayEventData;

UINTERFACE(meta=(CannotImplementInterfaceInBlueprint))
class COMBATTOOLSET_API UCTInputEventPayloadProvider : public UInterface
{
    GENERATED_BODY()
};

class COMBATTOOLSET_API ICTInputEventPayloadProvider
{
    GENERATED_BODY()
public:
    virtual void BuildInputEventPayload(const FGameplayAbilityActorInfo& Info, FGameplayEventData& Payload) const = 0;
};
