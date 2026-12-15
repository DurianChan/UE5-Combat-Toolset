#pragma once

#include "GameFramework/Actor.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Hitbox/CTHitboxTypes.h"
#include "CTProjectile.generated.h"

class USphereComponent;
struct FCTHitRecords;

UCLASS()
class COMBATTOOLSET_API UCTProjectileMovementComponent : public UProjectileMovementComponent
{
    GENERATED_BODY()
protected:
    virtual bool MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& NewRotation, bool bSweep,
        FHitResult* OutHit, ETeleportType Teleport) override;
};

UCLASS(Blueprintable)
class COMBATTOOLSET_API ACTProjectile : public AActor
{
    GENERATED_BODY()
public:
    ACTProjectile();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    virtual bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const override;
    static ACTProjectile* SpawnReplicatedCounterpart(AActor* Attacker, TSubclassOf<ACTProjectile> Class,
        const FTransform& Transform, const FCTHitPayload& Payload, const FCTHitPolicy& Policy);
    static ACTProjectile* SpawnPredictedProjectile(AActor* Attacker, TSubclassOf<ACTProjectile> Class,
        const FTransform& Transform, const FCTHitPayload& Payload, const FCTHitPolicy& Policy);
    void ConsumeContact();

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Hitbox")
    static ACTProjectile* SpawnProjectile(AActor* Attacker, TSubclassOf<ACTProjectile> Class,
        const FTransform& Transform, const FCTHitPayload& Payload, const FCTHitPolicy& Policy);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Hitbox")
    TObjectPtr<USphereComponent> Collision;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Hitbox")
    TObjectPtr<UCTProjectileMovementComponent> Movement;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hitbox", meta=(ClampMin="0.01"))
    float Lifetime = 5.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hitbox", meta=(ClampMin="0"))
    int32 PierceCount = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hitbox", meta=(Categories="GameplayCue"))
    FGameplayTag ImpactCue;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hitbox")
    bool bUseImpactArea = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hitbox", meta=(EditCondition="bUseImpactArea"))
    FCTAreaQuery ImpactArea;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hitbox")
    TEnumAsByte<ECollisionChannel> TraceChannel = CTHitboxChannel;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float DeltaSeconds) override;

private:
    friend class UCTProjectileMovementComponent;
    static ACTProjectile* SpawnInternal(AActor* Attacker, TSubclassOf<ACTProjectile> Class, const FTransform& Transform,
        const FCTHitPayload& Payload, const FCTHitPolicy& Policy, bool bLocal, bool bHasPredictedCopy);
    void SweepImpactArea(FVector Location, FVector Normal);
    void SweepTargets(const FVector& Start, const FVector& End);
    UFUNCTION()
    void OnStopped(const FHitResult& Hit);
    UFUNCTION(NetMulticast, Unreliable)
    void PlayImpactCue(FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal);

    UPROPERTY(Transient)
    FCTHitPayload Payload;
    UPROPERTY(Replicated)
    FCTHitPolicy Policy;
    UPROPERTY(Replicated)
    FCTHitPresentation Presentation;
    UPROPERTY(Replicated)
    FGenericTeamId Team = FGenericTeamId::NoTeam;
    UPROPERTY(Replicated)
    int64 ReportSource = 0;
    UPROPERTY(Replicated)
    int32 HitIndex = 0;
    int32 FireSequence = 0;
    bool bLocalProjectile = false;
    bool bLocallySpent = false;
    bool bRemoteOwner = false;
    FVector PreviousLocation = FVector::ZeroVector;
    UPROPERTY(Replicated)
    FVector_NetQuantize LaunchLocation = FVector::ZeroVector;
    TSharedPtr<FCTHitRecords> Records;
    TWeakObjectPtr<AActor> Attacker;
    int64 ImpactCount = 0;
};
