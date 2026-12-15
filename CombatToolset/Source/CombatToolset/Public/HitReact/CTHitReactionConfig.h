#pragma once

#include "Hitbox/CTHitData.h"
#include "CTHitReactionConfig.generated.h"

class UAnimMontage;
class FDataValidationContext;

UENUM(BlueprintType)
enum class ECTHitReactLevel : uint8 { None, Normal, Large };

UENUM(BlueprintType)
enum class ECTKnockbackDirectionMode : uint8 { AttackerForward, AwayFromSource };

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitReactionConfig
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reaction")
    bool bFaceSourceOnLarge = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reaction", meta=(Categories="Hit.Strength"))
    TMap<FGameplayTag, ECTHitReactLevel> StrengthToLevel;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    TMap<ECTHitDirection, FGameplayTag> NormalTags;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    TArray<FGameplayTag> LargeTags;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag DeathTag;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reaction")
    ECTKnockbackDirectionMode KnockbackDirectionMode = ECTKnockbackDirectionMode::AttackerForward;

    FVector ResolveKnockbackDirection(FVector TowardSource, FVector VictimForward, FVector MeleeForward) const;
    bool IsConfigured() const;
    ECTHitReactLevel ResolveLevel(FGameplayTag Strength) const;
    FGameplayTag FindTag(ECTHitReactLevel Level, ECTHitDirection Direction, int32 Variant) const;
#if WITH_EDITOR
    void Validate(FDataValidationContext& Context) const;
#endif
};
