#pragma once

#include "Components/ActorComponent.h"
#include "Core/CameraRigInstanceID.h"
#include "GameplayTagContainer.h"
#include "LockOn/CTLockOnTypes.h"
#include "CTLockOnComponent.generated.h"

class APlayerController;
class UAbilitySystemComponent;
class UCameraRigAsset;
class UEnhancedInputComponent;
class UInputAction;
class UUserWidget;
class UWidgetComponent;
struct FInputActionValue;
namespace UE::Cameras { class FCameraModifierService; }

UCLASS(ClassGroup=(Combat), Blueprintable, meta=(BlueprintSpawnableComponent))
class COMBATTOOLSET_API UCTLockOnComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UCTLockOnComponent();

    /** For pawns whose movement interface sets local CMC flags without sending a separate strafe RPC. */
    UPROPERTY(EditDefaultsOnly, Category="Lock On|Movement")
    bool bApplyReplicatedStrafe = false;

    UFUNCTION(BlueprintPure, Category="Lock On")
    bool IsLockedOn() const { return IsValid(GetLockOnTarget()); }

    UFUNCTION(BlueprintPure, Category="Lock On")
    AActor* GetLockOnTarget() const;

    UFUNCTION(BlueprintPure, Category="Lock On")
    FVector GetLockOnPointLocation() const;

    UPROPERTY(BlueprintAssignable, Category="Lock On")
    FCTLockOnTargetChanged OnLockOnTargetChanged;

    UPROPERTY(BlueprintAssignable, Category="Lock On")
    FCTLockOnEnded OnLockOnEnded;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Search", meta=(ClampMin="1"))
    float MaxLockDistance = 1500.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Search", meta=(ClampMin="1", ClampMax="180"))
    float MaxSearchAngle = 60.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Search", meta=(ClampMin="0"))
    float AngleWeight = 0.7f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Search", meta=(ClampMin="0"))
    float DistanceWeight = 0.3f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Search")
    TEnumAsByte<ECollisionChannel> SearchChannel = ECC_Pawn;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Search")
    TEnumAsByte<ECollisionChannel> SightChannel = ECC_Visibility;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Search")
    FName LockOnSocketName = TEXT("spine_03");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Break", meta=(ClampMin="1"))
    float BreakDistance = 2000.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Break", meta=(ClampMin="0"))
    float LostSightTimeout = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="0"))
    float YawInterpSpeed = 10.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera")
    float PitchOffset = -10.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="0"))
    float PlayerPitchRange = 15.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera")
    TObjectPtr<UCameraRigAsset> LockOnCameraRig;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Input")
    TObjectPtr<UInputAction> LockOnAction;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Input")
    TObjectPtr<UInputAction> SwitchAction;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Input", meta=(ClampMin="0"))
    float SwitchCooldown = 0.2f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Input", meta=(ClampMin="0", ClampMax="1"))
    float FlickThreshold = 0.7f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Input", meta=(ClampMin="0", ClampMax="1"))
    float FlickResetThreshold = 0.3f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Input")
    bool bInvertWheelSwitch = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|UI")
    TSubclassOf<UUserWidget> LockOnWidgetClass;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|UI")
    FIntPoint WidgetDrawSize = FIntPoint(32, 32);

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTick) override;

private:
    friend class FCTLockOnComponentTest;
    friend class FCTExecutionTest;
    friend struct FCTCounterControlLock;
    int32 ControlLockDepth = 0;
    friend class FCTCombatAITest;
    friend class FCTRemoteParry;
    friend class UCTGA_ParriedReaction;
    friend class UCTAbilitySystemComponent;

    void SetCounterVictim(bool bActive);
    bool bCounterVictim = false;
    friend class FCTLockOnNetworkTest;

    UFUNCTION()
    void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
    void RefreshInputBinding();
    void ClearInputBinding();
    APlayerController* GetLocalController() const;
    void ToggleLockOn();
    void HandleSwitch(const FInputActionValue& Value);
    void ResetFlick();
    void SwitchTarget(int32 Direction);

    AActor* SearchTarget(AActor* Excluded = nullptr, int32 Direction = 0) const;
    bool HasLineOfSight(AActor* Target, FVector ViewLocation, FVector Point) const;
    void BeginLockOn(AActor* Target);
    void EndLockOn(ECTLockOnEndReason Reason);
    void ChangeTarget(AActor* Target);
    void RecoverTarget(AActor* Excluded);
    void UnwatchTarget();
    void UpdateWidget();
    void StartCameraModifier(APlayerController* Controller);
    void StopCameraModifier(bool bImmediately);
    void UpdateStrafe();
    void PreserveStrafeOverride();
    void UpdateControlRotation(APlayerController& Controller, FVector Point, float DeltaTime);

    UFUNCTION()
    void HandleTargetEndPlay(AActor* Actor, EEndPlayReason::Type Reason);
    void HandleTargetTag(FGameplayTag Tag, int32 Count);
    void HandleOwnerDead(FGameplayTag Tag, int32 Count);

    UFUNCTION(Server, Reliable)
    void ServerSetLockOnTarget(AActor* Target);
    void SetServerTarget(AActor* Target);

    UPROPERTY(Replicated)
    TObjectPtr<AActor> ServerLockOnTarget;
    UPROPERTY(Transient)
    TObjectPtr<UWidgetComponent> TargetWidget;
    TWeakObjectPtr<AActor> LocalTarget;
    TWeakObjectPtr<APlayerController> BoundController;
    TWeakObjectPtr<UEnhancedInputComponent> BoundInput;
    TArray<uint32, TInlineAllocator<4>> InputHandles;
    TWeakObjectPtr<UAbilitySystemComponent> TargetASC;
    TWeakObjectPtr<UAbilitySystemComponent> OwnerASC;
    TWeakObjectPtr<UAbilitySystemComponent> TaggedServerASC;
    FDelegateHandle TargetDeadHandle;
    FDelegateHandle TargetUntargetableHandle;
    FDelegateHandle OwnerDeadHandle;
    TWeakPtr<UE::Cameras::FCameraModifierService> CameraModifier;
    FCameraRigInstanceID CameraRigID;

    bool bLocallyLocked = false;
    bool bEndingPlay = false;
    bool bOverridingStrafe = false;
    bool bWarnedMissingMovementInterface = false;
    bool bStrafeBeforeOverride = false;
    bool bAppliedStrafe = false;
    bool bFlickLatched = false;
    double LastSwitchTime = -1.e10;
    float LostSightTime = 0.f;
    float PlayerPitch = 0.f;
    FRotator AppliedRotation = FRotator::ZeroRotator;
};
