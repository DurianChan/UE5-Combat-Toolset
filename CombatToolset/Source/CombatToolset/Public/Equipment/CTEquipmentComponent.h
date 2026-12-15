#pragma once

#include "Abilities/CTAbilitySet.h"
#include "Components/ActorComponent.h"
#include "Equipment/CTEquipmentTypes.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "CTEquipmentComponent.generated.h"

class UAbilitySystemComponent;
class UCTCombatAnimSet;
struct FStreamableHandle;

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTEquipmentEntry : public FFastArraySerializerItem
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Equipment")
    FGameplayTag SlotTag;

    UPROPERTY(BlueprintReadOnly, Category="Equipment")
    FName RowName;

    UPROPERTY(BlueprintReadOnly, Category="Equipment")
    int32 InstanceId = INDEX_NONE;

    UPROPERTY(NotReplicated, Transient, BlueprintReadOnly, Category="Equipment")
    TObjectPtr<ACTEquipmentActor> Actor;
};

USTRUCT()
struct FCTEquipmentList : public FFastArraySerializer
{
    GENERATED_BODY()

    UPROPERTY()
    TArray<FCTEquipmentEntry> Entries;

    UPROPERTY(NotReplicated, Transient)
    TObjectPtr<UCTEquipmentComponent> Owner;

    bool NetDeltaSerialize(FNetDeltaSerializeInfo& Params)
    {
        return FastArrayDeltaSerialize<FCTEquipmentEntry, FCTEquipmentList>(Entries, Params, *this);
    }

    void PostReplicatedReceive(const FPostReplicatedReceiveParameters& Params);
};

template<>
struct TStructOpsTypeTraits<FCTEquipmentList> : TStructOpsTypeTraitsBase2<FCTEquipmentList>
{
    enum { WithNetDeltaSerializer = true };
};

USTRUCT()
struct FCTEquipmentSelection
{
    GENERATED_BODY()

    UPROPERTY()
    FGameplayTag Slot;

    UPROPERTY()
    ECTEquipState State = ECTEquipState::Unequipped;

    UPROPERTY()
    int32 InstanceId = INDEX_NONE;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCTSlotChanged, FGameplayTag, Slot, FName, RowName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCTActiveSlotChanged, FGameplayTag, Slot);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCTEquipStateChanged, ECTEquipState, State);

UCLASS(ClassGroup=(Combat), Blueprintable, meta=(BlueprintSpawnableComponent))
class COMBATTOOLSET_API UCTEquipmentComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UCTEquipmentComponent();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(RequiredAssetDataTags="RowStructure=/Script/CombatToolset.CTWeaponRow"))
    TObjectPtr<UDataTable> WeaponTable;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
    TObjectPtr<UCTCombatAnimSet> CombatAnimations;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
    TArray<FCTEquipmentSlotDef> Slots;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
    FName UnarmedRow = TEXT("Unarmed");

    UPROPERTY(EditAnywhere, Category="Equipment")
    TSubclassOf<ACTEquipmentActor> DefaultActorClass;

    UPROPERTY(EditAnywhere, Category="Equipment")
    bool bPreloadAssets = true;

    UPROPERTY(BlueprintAssignable, Category="Equipment")
    FCTSlotChanged OnSlotChanged;

    UPROPERTY(BlueprintAssignable, Category="Equipment")
    FCTActiveSlotChanged OnActiveSlotChanged;

    UPROPERTY(BlueprintAssignable, Category="Equipment")
    FCTEquipStateChanged OnEquipStateChanged;

    UFUNCTION(BlueprintCallable, Category="Equipment")
    void InitializeWithAbilitySystem(UAbilitySystemComponent* ASC);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Equipment")
    bool EquipToSlot(FGameplayTag Slot, FName Row, FName& OutReplacedRow);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Equipment")
    bool ClearSlot(FGameplayTag Slot);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Equipment")
    bool SetActiveSlot(FGameplayTag Slot);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Equipment")
    bool SetEquipState(ECTEquipState State);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Equipment")
    bool DropSlot(FGameplayTag Slot, FVector Impulse);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Equipment")
    bool PickupWeapon(ACTWeaponPickup* Pickup);

    UFUNCTION(BlueprintCallable, Category="Equipment")
    bool RequestActivateSlot(FGameplayTag Slot);

    UFUNCTION(BlueprintCallable, Category="Equipment")
    bool RequestCycleSlot(bool bNext = true);

    UFUNCTION(BlueprintCallable, Category="Equipment")
    void ApplyVisualAttachment(ECTEquipState State);

    UFUNCTION(BlueprintPure, Category="Equipment")
    FName GetWeaponInSlot(FGameplayTag Slot) const;

    UFUNCTION(BlueprintPure, Category="Equipment")
    FGameplayTag GetActiveSlot() const { return Selection.Slot; }

    UFUNCTION(BlueprintPure, Category="Equipment")
    ECTEquipState GetEquipState() const;

    UFUNCTION(BlueprintPure, Category="Equipment")
    bool GetActiveWeaponRow(FCTWeaponRow& OutRow) const;
    const FCTWeaponPoseFragment* GetHeldWeaponPose() const;

    const FCTHitReactionConfig* GetHitReactionConfig() const;

    UFUNCTION(BlueprintPure, Category="Equipment")
    ACTEquipmentActor* GetActiveWeaponActor() const;

    UFUNCTION(BlueprintPure, Category="Equipment")
    TArray<FCTEquipmentEntry> GetAllEntries() const { return Equipment.Entries; }

    UFUNCTION(BlueprintPure, Category="Equipment")
    bool FindFragmentByStruct(const UScriptStruct* FragmentStruct, FInstancedStruct& OutFragment) const;

    template<class T>
    const T* FindFragment() const
    {
        const FInstancedStruct* Fragment = FindFragmentInternal(T::StaticStruct());
        return Fragment ? Fragment->GetPtr<T>() : nullptr;
    }

    static UCTEquipmentComponent* FindEquipment(AActor* Actor);
    UAbilitySystemComponent* GetAbilitySystem() const { return AbilitySystem.Get(); }
    const FCTEquipmentEntry* FindEntry(FGameplayTag Slot) const;
    const FCTWeaponRow* FindRow(FName RowName) const;
    FGameplayTag GetCycleTarget(bool bNext) const;
    FGameplayTag ResolveRequestedSlot(const FGameplayEventData* Event) const;
    bool IsRowReady(FName RowName) const;
    void ApplySlotAttachment(FGameplayTag Slot, ECTEquipState State);
    void ResetVisualAttachment();

#if WITH_EDITOR
    virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    UFUNCTION(BlueprintNativeEvent, Category="Equipment")
    USceneComponent* GetAttachmentTarget() const;

private:
    friend struct FCTEquipmentList;

    UFUNCTION()
    void OnRep_Selection();

    bool CanModify() const;
    bool IsConfiguredSlot(FGameplayTag Slot) const;
    void LoadRow(FName RowName);
    void DiscoverAbilitySystem();
    void RemoveAbilityBinding();
    void Refresh();
    void RefreshVisuals();
    void RefreshLinkedAnimLayer(USkeletalMeshComponent* Mesh);

    UFUNCTION()
    void OnLayerAnimInitialized();

    TWeakObjectPtr<USkeletalMeshComponent> LayerMesh;
    void RefreshAbilitySystem();
    void RefreshNotifications();
    void BroadcastChange(FGameplayTag Slot, FName RowName);
    ACTWeaponPickup* SpawnPickup(FName RowName, FVector Impulse, const FTransform& Transform);

    const FCTWeaponRow* GetSelectedRow() const;
    const FInstancedStruct* FindFragmentInternal(const UScriptStruct* FragmentStruct) const;

    UPROPERTY(Replicated)
    FCTEquipmentList Equipment;

    UPROPERTY(ReplicatedUsing=OnRep_Selection)
    FCTEquipmentSelection Selection;

    UPROPERTY(Transient)
    TMap<int32, TObjectPtr<ACTEquipmentActor>> LocalActors;

    UPROPERTY(Transient)
    FCTAbilitySetGrantedHandles GrantedHandles;

    UPROPERTY(Transient)
    TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;

    UPROPERTY(Transient)
    TWeakObjectPtr<UAnimInstance> LayerAnimInstance;

    UPROPERTY(Transient)
    TSubclassOf<UAnimInstance> LinkedLayer;

    TMap<FName, TSharedPtr<FStreamableHandle>> RowLoads;
    TMap<FGameplayTag, int32> PublishedEntries;
    FGameplayTag PublishedSlot;
    ECTEquipState PublishedState = ECTEquipState::Unequipped;
    FGameplayTagContainer AppliedTags;
    FName GrantedRow;
    int32 GrantedInstance = INDEX_NONE;
    int32 NextInstance = 0;
    int32 VisualInstance = INDEX_NONE;
    ECTEquipState VisualState = ECTEquipState::Unequipped;
    FTimerHandle ASCRetry;
    bool bRefreshing = false;
    bool bStopping = false;
};
