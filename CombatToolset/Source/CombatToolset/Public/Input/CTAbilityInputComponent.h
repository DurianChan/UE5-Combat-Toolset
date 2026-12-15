#pragma once

#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "TimerManager.h"
#include "CTAbilityInputComponent.generated.h"

class AController;
class APawn;
class APlayerController;
class UCTAbilitySystemComponent;
class UCTGA_MeleeCombo;
class UGameplayAbility;
class UDataTable;
class UEnhancedInputComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UInputMappingContext;

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTInputBinding
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
    TObjectPtr<UInputAction> Action;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input", meta=(Categories="Input"))
    FGameplayTag InputTag;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input", meta=(ClampMin="0", ClampMax="1"))
    float ChargeThreshold = 0.f;
};

UCLASS(BlueprintType)
class COMBATTOOLSET_API UCTInputConfig : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input")
    TArray<FCTInputBinding> Bindings;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input")
    TObjectPtr<UInputMappingContext> MappingContext;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input")
    int32 MappingPriority = 0;
};

UCLASS(ClassGroup=(Combat), Blueprintable, meta=(BlueprintSpawnableComponent))
class COMBATTOOLSET_API UCTAbilityInputComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input")
    TObjectPtr<UCTInputConfig> InputConfig;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    UFUNCTION()
    void OnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

    void UnbindInput();
    void InputStarted(FGameplayTag Tag, float ChargeThreshold);
    void InputEnded(FGameplayTag Tag, bool bCanceled);
    void RouteTag(FGameplayTag Tag, bool bPressed);
    UCTAbilitySystemComponent* ResolveAbilitySystem() const;
    void HoldThresholdReached();
    void ResolveAttackPress(bool bCharge);
    void ClearAttackPress(bool bCancel);
    void OnAbilityActivated(UGameplayAbility* Ability);

    struct FAttackPress
    {
        FGameplayTag Input;
        FGameplayTag ChargedInput;
        TWeakObjectPtr<UCTGA_MeleeCombo> Combo;
        TWeakObjectPtr<UDataTable> Table;
        uint32 Step = 0;
        double Deadline = 0;
        bool bAdvance = false;
        bool bContinuesActiveAbility = false;
    };

    UPROPERTY(Transient)
    TObjectPtr<UEnhancedInputComponent> Input;

    TWeakObjectPtr<APlayerController> BoundController;
    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InputSubsystem;
    TWeakObjectPtr<UInputMappingContext> AddedContext;
    TMap<FGameplayTag, int32> HeldTags;
    TMap<FGameplayTag, FGameplayTag> ChargedPresses;
    TOptional<FAttackPress> PendingAttack;
    TWeakObjectPtr<UCTAbilitySystemComponent> PendingAttackASC;
    FDelegateHandle ActivationDelegate;
    FTimerHandle ChargeTimer;
};
