#pragma once

#include "UObject/Interface.h"
#include "CTLockOnInterfaces.generated.h"

class AActor;
class USceneComponent;

UINTERFACE(BlueprintType)
class UCTLockOnMovementInterface : public UInterface
{
    GENERATED_BODY()
};

class COMBATTOOLSET_API ICTLockOnMovementInterface
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Lock On")
    bool GetWantsToStrafe() const;

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Lock On")
    void SetWantsToStrafe(bool bWantsToStrafe);

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Lock On")
    bool GetWantsToSprint() const;
};

UINTERFACE(BlueprintType)
class UCTLockOnTargetInterface : public UInterface
{
    GENERATED_BODY()
};

class COMBATTOOLSET_API ICTLockOnTargetInterface
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Lock On")
    bool CanBeLockedOn(const AActor* Instigator) const;
    virtual bool CanBeLockedOn_Implementation(const AActor* Instigator) const { return true; }

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Lock On")
    USceneComponent* GetLockOnPoint(FName& OutSocket) const;
    virtual USceneComponent* GetLockOnPoint_Implementation(FName& OutSocket) const
    {
        OutSocket = NAME_None;
        return nullptr;
    }
};
