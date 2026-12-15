#pragma once

#include "Animation/AnimationAsset.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CTCombatAnimSet.generated.h"

/** The avatar's complete set of combat animations. Tags are shared by all skeletons. */
UCLASS(BlueprintType)
class COMBATTOOLSET_API UCTCombatAnimSet : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    TMap<FGameplayTag, TObjectPtr<UAnimationAsset>> Animations;

    UFUNCTION(BlueprintPure, Category="Combat|Animation")
    UAnimationAsset* FindAnimation(UPARAM(meta=(Categories="Animation")) FGameplayTag Tag) const;

    static const UCTCombatAnimSet* ForOwner(const AActor* Owner);

    template<typename T>
    static T* ForActor(const AActor* Owner, FGameplayTag Tag)
    {
        const auto* Set = ForOwner(Owner);
        return Set ? Cast<T>(Set->FindAnimation(Tag)) : nullptr;
    }

#if WITH_EDITOR
    // Editor-only reference for tools authoring the source clips. Never used to select an avatar at runtime.
    static const UCTCombatAnimSet* AuthoringSet();
    static FGameplayTag AuthoredTag(const UAnimationAsset* Asset);
    template<typename T> static T* Authored(FGameplayTag Tag)
    {
        const auto* Set = AuthoringSet();
        return Set ? Cast<T>(Set->FindAnimation(Tag)) : nullptr;
    }

    virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
