#pragma once

#include "GameplayTagContainer.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CTMovementLibrary.generated.h"

UCLASS()
class COMBATTOOLSET_API UCTMovementLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintPure, Category="Combat Toolset|Movement")
    static bool HasMovementTag(const AActor* Actor, FGameplayTag Tag);
};
