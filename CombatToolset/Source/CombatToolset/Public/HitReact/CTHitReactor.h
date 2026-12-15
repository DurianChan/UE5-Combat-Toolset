#pragma once

#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Engine/NetSerialization.h"
#include "HitReact/CTHitReactionConfig.h"
#include "UObject/Interface.h"
#include "CTHitReactor.generated.h"

struct FGameplayEventData;

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitReactTargetData : public FGameplayAbilityTargetData
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    FGameplayTag AnimationTag;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    ECTHitReactLevel Level = ECTHitReactLevel::None;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    ECTHitDirection Direction = ECTHitDirection::F;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    int32 LargeVariant = INDEX_NONE;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    FVector_NetQuantizeNormal KnockbackDirection = FVector::ForwardVector;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    float KnockbackDistance = 0.f;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    float KnockbackDuration = 0.15f;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    float VictimHitStop = 0.f;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    bool bFaceSource = false;
    UPROPERTY(BlueprintReadWrite, Category="Reaction")
    float FacingYaw = 0.f;

    virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
    bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
    bool IsValidReaction() const;
    static const FCTHitReactTargetData* Find(const FGameplayEventData* Event);
};

template<>
struct TStructOpsTypeTraits<FCTHitReactTargetData> : TStructOpsTypeTraitsBase2<FCTHitReactTargetData>
{
    enum { WithNetSerializer = true, WithCopy = true };
};

UINTERFACE(BlueprintType)
class COMBATTOOLSET_API UCTHitReactor : public UInterface
{
    GENERATED_BODY()
};

class COMBATTOOLSET_API ICTHitReactor
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, Category="Hit Reaction")
    FCTHitReactTargetData BuildHitReaction(AActor* Victim, const FCTHitReactionParams& Params, FVector SourceLocation) const;
};
