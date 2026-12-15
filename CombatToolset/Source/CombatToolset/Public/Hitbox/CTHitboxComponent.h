#pragma once

#include "Components/ActorComponent.h"
#include "Hitbox/CTHitboxTypes.h"
#include "CTHitboxComponent.generated.h"

class UAbilitySystemComponent;
class UAnimSequenceBase;
class USkeletalMeshComponent;
struct FAbilityEndedData;
struct FCTActiveHitWindow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCTHitDelegate, AActor*, Target, const FHitResult&, Hit);

UCLASS(ClassGroup=(Combat), Blueprintable, meta=(BlueprintSpawnableComponent))
class COMBATTOOLSET_API UCTHitboxComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UCTHitboxComponent();

    FCTHitWindowHandle BeginWindow(const FGameplayTagContainer& HitboxTags, const FCTHitPolicy& Policy, const FCTHitPayload& Payload);
    void EndWindow(FCTHitWindowHandle Handle);
    void EndWindowsFromSource(const UObject* Source);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Hitbox")
    int32 ApplyAreaHit(const FCTAreaQuery& Area, const FCTHitPayload& Payload, FVector TargetLocation = FVector::ZeroVector);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Hitbox")
    bool ApplyDirectHit(AActor* Target, const FHitResult& Hit, const FCTHitPayload& Payload);

    void NotifyWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback, const UObject* Notify,
        const FGameplayTagContainer& Tags, const FCTHitPolicy& Policy, int32 HitIndex, bool bBegin);
    void NotifyAreaHit(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback,
        const FCTAreaQuery& Area, int32 HitIndex);

    void DetectRemoteTargetArea(UAnimSequenceBase* Animation, int32 HitIndex, const FCTAreaQuery& Area,
        const FTransform& Center, int64 SourceSerial);

    UFUNCTION(BlueprintNativeEvent, Category="Hitbox")
    bool ResolveHitData(UAnimSequenceBase* Animation, int32 HitIndex, FCTHitData& Out) const;

    UPROPERTY(BlueprintAssignable, Category="Hitbox")
    FCTHitDelegate OnHit;
    UPROPERTY(BlueprintAssignable, Category="Hitbox")
    FCTHitDelegate OnLocalHit;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hitbox")
    TEnumAsByte<ECollisionChannel> TraceChannel = CTHitboxChannel;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
    struct FNotifyWindow
    {
        TWeakObjectPtr<USkeletalMeshComponent> Mesh;
        TWeakObjectPtr<UAnimSequenceBase> Animation;
        TWeakObjectPtr<const UObject> Notify;
        TWeakObjectPtr<const UObject> Source;
        int32 Playback = INDEX_NONE;
        FCTHitWindowHandle Handle;
        FGameplayTagContainer VisualTags;
    };

    FCTHitWindowHandle OpenWindow(const FGameplayTagContainer& Tags, const FCTHitPolicy& Policy,
        const FCTHitPayload& Payload, UAnimSequenceBase* Animation, int32 Playback);
    mutable bool bWarnedMissingHitData = false;
    void DetectNotifyArea(UAnimSequenceBase* Animation, int32 Playback, const FCTAreaQuery& Area,
        const FCTHitPayload& Payload, const FTransform& Center, uint64 Source, int64 SourceSerial = 0);
    void SweepWindow(FCTActiveHitWindow& Window);
    void SendVisualEvent(const FGameplayTagContainer& Tags, bool bBegin) const;
    void OnAbilityEnded(const FAbilityEndedData& Data);
    TArray<FNotifyWindow> NotifyWindows;
    TMap<uint64, TSharedPtr<FCTActiveHitWindow>> Windows;
    TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
    uint64 NextWindow = 0;
    bool bStopping = false;
};
