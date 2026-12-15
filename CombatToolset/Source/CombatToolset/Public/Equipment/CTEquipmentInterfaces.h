#pragma once

#include "UObject/Interface.h"
#include "CTEquipmentInterfaces.generated.h"

class UCTEquipmentComponent;

UINTERFACE(BlueprintType)
class COMBATTOOLSET_API UCTEquipmentOwner : public UInterface
{
    GENERATED_BODY()
};

class COMBATTOOLSET_API ICTEquipmentOwner
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Equipment")
    UCTEquipmentComponent* GetEquipmentComponent() const;
};

UINTERFACE(BlueprintType)
class COMBATTOOLSET_API UCTInteractable : public UInterface
{
    GENERATED_BODY()
};

class COMBATTOOLSET_API ICTInteractable
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, BlueprintAuthorityOnly, Category="Interaction")
    bool Interact(AActor* Interactor);
};
