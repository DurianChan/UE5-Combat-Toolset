#pragma once

#include "Equipment/CTEquipmentTypes.h"
#include "GameplayEffectTypes.h"
#include "Hitbox/CTHitData.h"
#include "CTComboTypes.generated.h"

class UGameplayEffect;

namespace CTCombo
{
    bool IsTimingDebugEnabled();
}

UENUM(BlueprintType)
enum class ECTComboWindow : uint8
{
    Cancel, HitDetection UMETA(Hidden, Deprecated, DeprecationMessage="Use CT Hit Window"),
    InputBuffer, Combo, Recovery, Count UMETA(Hidden)
};

UENUM(BlueprintType)
enum class ECTComboInput : uint8
{
    Advance, Restart
};

// Serialized layout retained for existing DataTables until the migration commandlet saves them.
USTRUCT()
struct COMBATTOOLSET_API FCTAttackData
{
    GENERATED_BODY()

    UPROPERTY()
    float DamageMultiplier = 1.f;
    UPROPERTY()
    FGameplayTag HitStrength;
    UPROPERTY()
    float PoiseDamage = 0.f;
    UPROPERTY()
    float HitStopSeconds = 0.f;
    UPROPERTY()
    float KnockbackDistance = 0.f;
    UPROPERTY()
    FGameplayTagContainer AttackTags;
    UPROPERTY()
    TSubclassOf<UGameplayEffect> DamageEffect;
    UPROPERTY()
    TMap<FGameplayTag, float> SetByCaller;
    UPROPERTY()
    FGameplayTag HitCue;
    UPROPERTY()
    float WarpDistance = 0.f;

    FCTHitData ToHitData() const;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTComboEdge
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo", meta=(Categories="Input"))
    FGameplayTag InputTag;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
    FName NextRow;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
    FGameplayTagRequirements Requirements;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTAttackRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
    FText DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo", meta=(Categories="Input"))
    FGameplayTagContainer EntryInputs;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
    FGameplayTagRequirements EntryRequirements;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
    int32 EntryPriority = 0;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag AnimationTag;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
    FName StartSection;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo|Charge")
    FGameplayTag ChargeInput;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo|Charge")
    FName ChargeHoldSection;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo|Charge")
    FName ChargeReleaseSection;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo", meta=(ClampMin="0.01"))
    float PlayRate = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
    TArray<FCTComboEdge> Next;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hit")
    FCTHitData DefaultHit;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hit")
    TArray<FCTHitOverride> HitOverrides;
    // A duration or infinite effect applied to the attacker for this combo step.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Defense")
    TSubclassOf<UGameplayEffect> ArmorEffect;

#if WITH_EDITORONLY_DATA
    UPROPERTY()
    ECTArmorLevel Armor = ECTArmorLevel::None;
    UPROPERTY()
    FCTAttackData Attack;
    UPROPERTY()
    TArray<FCTAttackData> Hits;
#endif

    FCTHitData ComposeHit(int32 HitIndex) const;
    bool IsCharged() const { return ChargeInput.IsValid(); }
#if WITH_EDITOR
    bool HasLegacyHitData() const;
#endif

    static FName ResolveEntry(const UDataTable& Table, FGameplayTag Input, const FGameplayTagContainer& Tags);
    static FName ResolveNext(const UDataTable& Table, FName From, FGameplayTag Input, const FGameplayTagContainer& Tags);
#if WITH_EDITOR
    virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
    virtual void OnDataTableChanged(const UDataTable* Table, FName RowName) override;
    static EDataValidationResult ValidateGraph(const UDataTable& Table, FDataValidationContext& Context);
#endif
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTComboFragment : public FCTWeaponFragment
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo", meta=(RequiredAssetDataTags="RowStructure=/Script/CombatToolset.CTAttackRow"))
    TSoftObjectPtr<UDataTable> ComboTable;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTComboStepMessage
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Combo")
    TObjectPtr<AActor> Attacker;
    UPROPERTY(BlueprintReadOnly, Category="Combo")
    FName Row;
};

COMBATTOOLSET_API FGameplayTag CTComboWindowEvent(ECTComboWindow Type, bool bBegin);
