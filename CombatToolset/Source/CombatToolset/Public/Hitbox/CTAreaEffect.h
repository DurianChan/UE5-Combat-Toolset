#pragma once

#include "GameFramework/Actor.h"
#include "Hitbox/CTHitboxTypes.h"
#include "CTAreaEffect.generated.h"

struct FCTHitRecords;

UCLASS(Blueprintable)
class COMBATTOOLSET_API ACTAreaEffect : public AActor
{
    GENERATED_BODY()
public:
    ACTAreaEffect();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Hitbox")
    static ACTAreaEffect* SpawnAreaEffect(AActor* Attacker, TSubclassOf<ACTAreaEffect> Class,
        const FCTAreaQuery& Area, const FCTHitPayload& Payload, FVector TargetLocation);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category="Hitbox", meta=(ClampMin="0"))
    float WarmupTime = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category="Hitbox", meta=(ClampMin="0"))
    float Duration = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category="Hitbox", meta=(ClampMin="0.01"))
    float TickInterval = 0.25f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category="Hitbox")
    FCTAreaQuery Area;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hitbox")
    TEnumAsByte<ECollisionChannel> TraceChannel = CTHitboxChannel;
    UPROPERTY(BlueprintReadOnly, Replicated, Category="Hitbox")
    double ServerStartTime = 0;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    void Advance();
    UPROPERTY(Transient)
    FCTHitPayload Payload;
    TSharedPtr<FCTHitRecords> Records;
    TWeakObjectPtr<AActor> Attacker;
    FGenericTeamId Team = FGenericTeamId::NoTeam;
    FTimerHandle Timer;
    int32 PulseIndex = INDEX_NONE;
    bool bSourceClosed = false;
    UPROPERTY(Replicated)
    FCTHitPresentation Presentation;
    UPROPERTY(Replicated)
    FGenericTeamId TeamSnapshot = FGenericTeamId::NoTeam;
    UPROPERTY(Replicated)
    int64 ReportSource = 0;
    UPROPERTY(Replicated)
    int32 HitIndex = 0;
};
