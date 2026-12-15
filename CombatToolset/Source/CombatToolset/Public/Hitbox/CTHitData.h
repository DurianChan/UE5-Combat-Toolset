#pragma once

#include "GameplayTagContainer.h"
#include "Templates/SubclassOf.h"
#include "CTHitData.generated.h"

class UGameplayEffect;

UENUM(BlueprintType)
enum class ECTHitDirection : uint8 { Auto, F, FL, FR, L, R, B };

UENUM(BlueprintType)
enum class ECTArmorLevel : uint8 { None, Light, Heavy };

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitReactionParams
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Reaction", meta=(Categories="Hit.Strength"))
    FGameplayTag Strength;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Reaction")
    ECTHitDirection Direction = ECTHitDirection::Auto;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Reaction", meta=(ClampMin="-1"))
    int32 LargeVariant = -1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Reaction", meta=(ClampMin="0"))
    float KnockbackDistance = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Reaction", meta=(ClampMin="0.01"))
    float KnockbackDuration = 0.15f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Reaction", meta=(ClampMin="0"))
    float VictimHitStop = 0.f;

    // Filled by the machine building the reaction for a confirmed direct melee hit.
    UPROPERTY(Transient)
    FVector MeleeForward = FVector::ZeroVector;

    bool operator==(const FCTHitReactionParams&) const = default;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitData
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hit")
    float DamageMultiplier = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hit", meta=(ClampMin="0"))
    float PostureDamage = 20.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hit")
    FCTHitReactionParams Reaction;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hit", meta=(ClampMin="0"))
    float AttackerHitStop = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hit")
    FGameplayTagContainer AttackTags;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hit", meta=(Categories="GameplayCue"))
    FGameplayTag HitCue;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hit")
    TSubclassOf<UGameplayEffect> DamageEffect;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hit")
    TMap<FGameplayTag, float> SetByCaller;

    bool operator==(const FCTHitData& Other) const;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitOverride
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Hit", meta=(ClampMin="0"))
    int32 HitIndex = 0;
    UPROPERTY(EditAnywhere, Category="Hit", meta=(InlineEditConditionToggle))
    bool bOverrideDamageMultiplier = false;
    UPROPERTY(EditAnywhere, Category="Hit", meta=(EditCondition="bOverrideDamageMultiplier"))
    float DamageMultiplier = 1.f;
    UPROPERTY(EditAnywhere, Category="Hit", meta=(InlineEditConditionToggle))
    bool bOverrideReaction = false;
    UPROPERTY(EditAnywhere, Category="Hit", meta=(EditCondition="bOverrideReaction"))
    FCTHitReactionParams Reaction;
    UPROPERTY(EditAnywhere, Category="Hit", meta=(InlineEditConditionToggle))
    bool bOverrideAttackerHitStop = false;
    UPROPERTY(EditAnywhere, Category="Hit", meta=(EditCondition="bOverrideAttackerHitStop", ClampMin="0"))
    float AttackerHitStop = 0.f;
    UPROPERTY(EditAnywhere, Category="Hit", meta=(InlineEditConditionToggle))
    bool bOverrideHitCue = false;
    UPROPERTY(EditAnywhere, Category="Hit", meta=(EditCondition="bOverrideHitCue", Categories="GameplayCue"))
    FGameplayTag HitCue;
    UPROPERTY(EditAnywhere, Category="Hit")
    FGameplayTagContainer ExtraAttackTags;
    UPROPERTY(EditAnywhere, Category="Hit")
    TMap<FGameplayTag, float> ExtraSetByCaller;
    UPROPERTY(EditAnywhere, Category="Hit")
    TSubclassOf<UGameplayEffect> DamageEffect;

    void Apply(FCTHitData& Hit) const;
};
