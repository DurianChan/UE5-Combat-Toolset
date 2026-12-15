#pragma once

#include "GameplayTagContainer.h"

#include "UObject/SoftObjectPtr.h"
#include "CTDodgeTypes.generated.h"

class UAnimMontage;

UENUM(BlueprintType)
enum class ECTDodgeDirection : uint8
{
    None, F, FR, R, BR, B, BL, L, FL
};

UENUM(BlueprintType)
enum class ECTDodgeWindow : uint8
{
    Invulnerable, Cancelable
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTDodgeMontages
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    TMap<ECTDodgeDirection, FGameplayTag> DirectionalTags;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag NoInputTag;

    const FGameplayTag* FindTag(ECTDodgeDirection Direction) const
    {
        const auto* Montage = Direction == ECTDodgeDirection::None ? &NoInputTag : DirectionalTags.Find(Direction);
        return Montage && Montage->IsValid() ? Montage : nullptr;
    }
};
