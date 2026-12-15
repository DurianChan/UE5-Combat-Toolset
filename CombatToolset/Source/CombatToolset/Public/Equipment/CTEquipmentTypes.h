#pragma once

#include "Dodge/CTDodgeTypes.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "HitReact/CTHitReactionConfig.h"
#include "Curves/CurveFloat.h"
#include "StructUtils/InstancedStruct.h"
#include "CTEquipmentTypes.generated.h"

class ACTEquipmentActor;
class ACTWeaponPickup;
class UAnimInstance;
class UAnimMontage;
class UAnimSequence;
class UCTAbilitySet;
class UCTEquipmentComponent;
class USkeletalMesh;
class UStaticMesh;
class UTexture2D;

UENUM(BlueprintType)
enum class ECTEquipState : uint8
{
    Unequipped,
    Equipping,
    Equipped,
    Unequipping
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTEquipmentMeshPart
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(Categories="Equipment.Part"))
    FGameplayTag PartTag;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
    TSoftObjectPtr<UStaticMesh> StaticMesh;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
    TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
    FName EquippedSocket;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
    FTransform EquippedOffset;

    // Keep the part in its equipped pose until the unequip montage ends, then hide it.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(DisplayName="Hide After Unequip"))
    bool bHideAfterUnequip = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(EditCondition="!bHideAfterUnequip"))
    FName UnequippedSocket;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(EditCondition="!bHideAfterUnequip"))
    FTransform UnequippedOffset;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTWeaponFragment
{
    GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTPoseBoneWeight
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Weapon Pose")
    FName Bone;

    UPROPERTY(EditAnywhere, Category="Weapon Pose", meta=(ClampMin="0", ClampMax="1"))
    float Weight = 1.f;

    UPROPERTY(EditAnywhere, Category="Weapon Pose")
    bool bIncludeChildren = true;

    bool operator==(const FCTPoseBoneWeight& Other) const = default;
};

USTRUCT(BlueprintType, meta=(DisplayName="CT Weapon Pose"))
struct COMBATTOOLSET_API FCTWeaponPoseFragment : public FCTWeaponFragment
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag UpperBodyPoseTag;

    UPROPERTY(EditAnywhere, Category="Weapon Pose")
    TArray<FCTPoseBoneWeight> BoneWeights;

    UPROPERTY(EditAnywhere, Category="Weapon Pose", meta=(ClampMin="0"))
    float BlendInTime = .2f;

    UPROPERTY(EditAnywhere, Category="Weapon Pose", meta=(ClampMin="0"))
    float BlendOutTime = .2f;

    UPROPERTY(EditAnywhere, Category="Weapon Pose")
    FRuntimeFloatCurve WeightBySpeed;

    UPROPERTY(EditAnywhere, Category="Weapon Pose", meta=(ClampMin="0", ClampMax="1"))
    float InAirWeight = 1.f;

    UPROPERTY(EditAnywhere, Category="Weapon Pose")
    bool bFreezeAtFirstFrame = false;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTWeaponRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Identity")
    FText DisplayName;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Identity")
    TSoftObjectPtr<UTexture2D> Icon;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Identity", meta=(Categories="Weapon.Type"))
    FGameplayTag WeaponType;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment Slots", meta=(Categories="Equipment.Slot"))
    FGameplayTagContainer AllowedSlots;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Weapon Visuals")
    TSoftClassPtr<ACTEquipmentActor> ActorClass;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Weapon Visuals")
    TArray<FCTEquipmentMeshPart> Meshes;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag EquipAnimationTag;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag UnequipAnimationTag;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equip Animation")
    TSoftClassPtr<UAnimInstance> LinkedAnimLayer;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat Grants")
    TArray<TSoftObjectPtr<UCTAbilitySet>> AbilitySets;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat Grants")
    FGameplayTagContainer GrantedTags;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ShowOnlyInnerProperties))
    FCTDodgeMontages DodgeMontages;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hit Reaction", meta=(ShowOnlyInnerProperties))
    FCTHitReactionConfig HitReaction;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Pickup and Drop")
    bool bDroppable = true;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Pickup and Drop")
    TSoftClassPtr<ACTWeaponPickup> PickupClass;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Extensions", meta=(BaseStruct="/Script/CombatToolset.CTWeaponFragment", ExcludeBaseStruct))
    TArray<FInstancedStruct> Fragments;

    void GetAssetPaths(TArray<FSoftObjectPath>& Paths) const;
    bool ShouldFinishUnequipAtMontageEnd() const;

#if WITH_EDITOR
    virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
    virtual void OnDataTableChanged(const UDataTable* DataTable, FName RowName) override;
#endif
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTEquipmentSlotDef
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Equipment", meta=(Categories="Equipment.Slot"))
    FGameplayTag SlotTag;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Equipment")
    FName DefaultRow;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTEquipmentChangedMessage
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Equipment")
    TObjectPtr<UCTEquipmentComponent> Equipment;

    UPROPERTY(BlueprintReadOnly, Category="Equipment")
    FGameplayTag Slot;

    UPROPERTY(BlueprintReadOnly, Category="Equipment")
    FGameplayTag ActiveSlot;

    UPROPERTY(BlueprintReadOnly, Category="Equipment")
    FName RowName;

    UPROPERTY(BlueprintReadOnly, Category="Equipment")
    ECTEquipState State = ECTEquipState::Unequipped;
};
