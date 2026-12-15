#pragma once

#include "Equipment/CTEquipmentInterfaces.h"
#include "GameFramework/Actor.h"
#include "CTWeaponPickup.generated.h"

class UDataTable;
class UMeshComponent;
class USphereComponent;
struct FStreamableHandle;

USTRUCT()
struct FCTPickupData
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Equipment")
    TObjectPtr<UDataTable> Table;

    UPROPERTY(EditAnywhere, Category="Equipment")
    FName RowName;
};

UCLASS(Blueprintable)
class COMBATTOOLSET_API ACTWeaponPickup : public AActor, public ICTInteractable
{
    GENERATED_BODY()

public:
    ACTWeaponPickup();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    virtual bool Interact_Implementation(AActor* Interactor) override;

    void Initialize(UDataTable* Table, FName RowName);
    void ApplyDropImpulse(FVector Impulse);
    bool Claim();
    void Release() { bClaimed = false; }

    UFUNCTION(BlueprintPure, Category="Equipment")
    FName GetRowName() const { return Data.RowName; }

    const UDataTable* GetWeaponTable() const { return Data.Table; }

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    UFUNCTION()
    void OnRep_Data();

    void RefreshMeshes();

    UPROPERTY(VisibleAnywhere, Category="Equipment")
    TObjectPtr<USphereComponent> PhysicsRoot;

    UPROPERTY(EditAnywhere, ReplicatedUsing=OnRep_Data, Category="Equipment")
    FCTPickupData Data;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UMeshComponent>> Meshes;

    TSharedPtr<FStreamableHandle> LoadHandle;
    bool bClaimed = false;
};
