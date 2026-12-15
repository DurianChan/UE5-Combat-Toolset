#pragma once

#include "Equipment/CTEquipmentTypes.h"
#include "GameFramework/Actor.h"
#include "CTEquipmentActor.generated.h"

class UMeshComponent;

UCLASS(Blueprintable)
class COMBATTOOLSET_API ACTEquipmentActor : public AActor
{
    GENERATED_BODY()

public:
    ACTEquipmentActor();

    void Initialize(const FCTWeaponRow& Row, USceneComponent* AttachTarget);

    UFUNCTION(BlueprintCallable, Category="Equipment")
    void ApplyState(ECTEquipState State);

    UFUNCTION(BlueprintPure, Category="Equipment")
    UMeshComponent* GetMeshByPart(FGameplayTag PartTag) const;

    UFUNCTION(BlueprintImplementableEvent, Category="Equipment")
    void OnEquipped();

    UFUNCTION(BlueprintImplementableEvent, Category="Equipment")
    void OnUnequipped();

    UFUNCTION(BlueprintImplementableEvent, Category="Equipment")
    void OnEquippedVisual();

    UFUNCTION(BlueprintImplementableEvent, Category="Equipment")
    void OnUnequippedVisual();

private:
    UPROPERTY(Transient)
    TMap<FGameplayTag, TObjectPtr<UMeshComponent>> PartMeshes;

    UPROPERTY(Transient)
    TArray<FCTEquipmentMeshPart> Parts;

    UPROPERTY(Transient)
    TWeakObjectPtr<USceneComponent> AttachmentTarget;

    TOptional<bool> bWasEquipped;
};
