#include "Animation/CTCombatAnimSet.h"
#include "CTAssetPaths.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Equipment/CTEquipmentComponent.h"
#include "GameFramework/Actor.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UAnimationAsset* UCTCombatAnimSet::FindAnimation(FGameplayTag Tag) const
{
    return Tag.IsValid() ? Animations.FindRef(Tag).Get() : nullptr;
}

const UCTCombatAnimSet* UCTCombatAnimSet::ForOwner(const AActor* Owner)
{
    const auto* Equipment = Owner ? Owner->FindComponentByClass<UCTEquipmentComponent>() : nullptr;
    return Equipment ? Equipment->CombatAnimations.Get() : nullptr;
}

#if WITH_EDITOR
const UCTCombatAnimSet* UCTCombatAnimSet::AuthoringSet()
{
    return LoadObject<UCTCombatAnimSet>(nullptr, *CTAssetPaths::Resolve(TEXT("Data/AnimationSets/DA_CombatAnimSet_Mannequin.DA_CombatAnimSet_Mannequin")));
}

FGameplayTag UCTCombatAnimSet::AuthoredTag(const UAnimationAsset* Asset)
{
    const auto* Set = Asset ? AuthoringSet() : nullptr;
    if (Set)
    {
        for (const auto& Pair : Set->Animations)
            if (Pair.Value == Asset) return Pair.Key;
    }
    if (Asset) UE_LOG(LogTemp, Error, TEXT("Missing animation tag for %s"), *Asset->GetPathName());
    return {};
}

EDataValidationResult UCTCombatAnimSet::IsDataValid(FDataValidationContext& Context) const
{
    Super::IsDataValid(Context);
    const USkeleton* Skeleton = nullptr;
    if (Animations.IsEmpty()) Context.AddError(INVTEXT("Combat animations are empty."));
    for (const auto& Pair : Animations)
    {
        const auto* Asset = Pair.Value.Get();
        if (!Pair.Key.IsValid() || !Asset || !Asset->GetSkeleton() ||
            (!Asset->IsA<UAnimSequence>() && !Asset->IsA<UAnimMontage>()))
        {
            Context.AddError(FText::Format(INVTEXT("Invalid combat animation at {0}."), Pair.Key.GetTagName().IsNone() ?
                INVTEXT("empty key") : FText::FromName(Pair.Key.GetTagName())));
            continue;
        }
        if (!Skeleton) Skeleton = Asset->GetSkeleton();
        if (Asset->GetSkeleton() != Skeleton)
            Context.AddError(FText::Format(INVTEXT("Mixed combat skeletons at {0}."), FText::FromName(Pair.Key.GetTagName())));
    }
    return Context.GetNumErrors() ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
