#pragma once

#include "Engine/DataAsset.h"
#include "HitReact/CTHitReactionConfig.h"
#include "CTHitReactionSet.generated.h"

class UAnimMontage;

// Legacy asset layout for importing reactions into DT_WeaponState.
UCLASS(Hidden, HideDropdown, NotBlueprintable)
class COMBATTOOLSET_API UCTHitReactionSet : public UPrimaryDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY()
    TMap<ECTHitDirection, TSoftObjectPtr<UAnimMontage>> NormalMontages;
    UPROPERTY()
    TArray<TSoftObjectPtr<UAnimMontage>> LargeMontages;
    UPROPERTY()
    bool bFaceSourceOnLarge = true;
    UPROPERTY()
    TMap<FGameplayTag, ECTHitReactLevel> StrengthToLevel;
    UPROPERTY()
    TSoftObjectPtr<UAnimMontage> DeathMontage;


};
