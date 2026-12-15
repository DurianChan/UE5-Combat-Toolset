#pragma once

#include "Actions/GAEAction.h"
#include "Hitbox/CTHitboxTypes.h"
#include "CTAction_SpawnProjectile.generated.h"

class ACTProjectile;

UCLASS(meta=(DisplayName="Spawn CT Projectile"))
class COMBATTOOLSET_API UCTAction_SpawnProjectile : public UGAEAction
{
    GENERATED_BODY()
public:
    UCTAction_SpawnProjectile();

    UPROPERTY(EditAnywhere, Category="Hitbox")
    TSubclassOf<ACTProjectile> ProjectileClass;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FName Socket;
    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(Categories="Equipment.Part"))
    FGameplayTag WeaponPart;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FVector Offset = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(ClampMin="0"))
    int32 HitIndex = 0;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FCTHitPolicy Policy;

    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};
