#pragma once

#include "Hitbox/CTHitboxTypes.h"
#include "UObject/Interface.h"
#include "CTHitPayloadProvider.generated.h"

struct FGameplayAbilityActorInfo;

UINTERFACE(meta=(CannotImplementInterfaceInBlueprint))
class COMBATTOOLSET_API UCTHitPayloadProvider : public UInterface
{
    GENERATED_BODY()
};

class COMBATTOOLSET_API ICTHitPayloadProvider
{
    GENERATED_BODY()

public:
    virtual bool MakeHitData(const FGameplayAbilityActorInfo& Info, int32 HitIndex, FCTHitData& Out) const { return false; }
    virtual bool MakeHitPayload(const FGameplayAbilityActorInfo& Info, int32 HitIndex, FCTHitPayload& Out) const = 0;
};
