#include "Movement/CTMovementLibrary.h"

#include "AbilitySystemComponent.h"
#include "Hitbox/CTHitLibrary.h"

bool UCTMovementLibrary::HasMovementTag(const AActor* Actor, FGameplayTag Tag)
{
    const auto* ASC = UCTHitLibrary::FindAbilitySystem(Actor);
    return ASC && ASC->HasMatchingGameplayTag(Tag);
}
