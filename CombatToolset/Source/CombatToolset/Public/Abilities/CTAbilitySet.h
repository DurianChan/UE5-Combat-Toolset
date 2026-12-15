#pragma once

#include "Abilities/GameplayAbilityTypes.h"
#include "Engine/DataAsset.h"
#include "CTAbilitySet.generated.h"

class UAbilitySystemComponent;
class UAttributeSet;
class UCTAbilitySystemComponent;
class UGameplayAbility;
class UGameplayEffect;

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTAbilityGrant
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Ability")
    TSubclassOf<UGameplayAbility> Ability;

    UPROPERTY(EditAnywhere, Category="Ability", meta=(ClampMin="1"))
    int32 Level = 1;

    UPROPERTY(EditAnywhere, Category="Ability")
    FGameplayTag InputTag;

    UPROPERTY(EditAnywhere, Category="Ability", meta=(Categories="Input"))
    FGameplayTagContainer InputTags;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTEffectGrant
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Effect")
    TSubclassOf<UGameplayEffect> Effect;

    UPROPERTY(EditAnywhere, Category="Effect")
    float Level = 1.f;
};

USTRUCT()
struct COMBATTOOLSET_API FCTAbilitySetGrantedHandles
{
    GENERATED_BODY()

    void TakeFromAbilitySystem(UAbilitySystemComponent* ASC);

    UPROPERTY()
    TArray<TObjectPtr<UAttributeSet>> Attributes;

    TArray<FGameplayAbilitySpecHandle> Abilities;
    TArray<FActiveGameplayEffectHandle> Effects;
};

UCLASS(BlueprintType)
class COMBATTOOLSET_API UCTAbilitySet : public UPrimaryDataAsset
{
    GENERATED_BODY()

public:
    void GiveToAbilitySystem(UAbilitySystemComponent* ASC, FCTAbilitySetGrantedHandles& OutHandles, UObject* Source = nullptr) const;

#if WITH_EDITOR
    virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

    UPROPERTY(EditAnywhere, Category="Ability Set")
    TArray<FCTAbilityGrant> Abilities;

    UPROPERTY(EditAnywhere, Category="Ability Set")
    TArray<FCTEffectGrant> Effects;

    UPROPERTY(EditAnywhere, Category="Ability Set")
    TArray<TSubclassOf<UAttributeSet>> AttributeSets;

private:
    friend class UCTAbilitySystemComponent;

    void GiveAttributeSets(UAbilitySystemComponent* ASC, FCTAbilitySetGrantedHandles& OutHandles) const;
    void GiveAbilities(UAbilitySystemComponent* ASC, FCTAbilitySetGrantedHandles& OutHandles, UObject* Source) const;
    void ApplyEffects(UAbilitySystemComponent* ASC, FCTAbilitySetGrantedHandles& OutHandles, UObject* Source,
        bool bAllowInstantEffects) const;
};
