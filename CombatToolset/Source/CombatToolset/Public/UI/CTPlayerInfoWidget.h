#pragma once

#include "AttributeSet.h"
#include "Blueprint/UserWidget.h"
#include "TimerManager.h"
#include "CTPlayerInfoWidget.generated.h"

class UAbilitySystemComponent;
class UCTAbilitySystemComponent;
class UGameInstance;
class UProgressBar;
struct FOnAttributeChangeData;

UCLASS(Abstract)
class COMBATTOOLSET_API UCTPlayerInfoWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

    UFUNCTION(BlueprintImplementableEvent, Category="Combat Toolset|UI")
    void OnAttributeRefreshed(float HealthPercent, float PosturePercent);

    UPROPERTY(BlueprintReadOnly, meta=(BindWidget))
    TObjectPtr<UProgressBar> HealthBar;

    UPROPERTY(BlueprintReadOnly, meta=(BindWidget))
    TObjectPtr<UProgressBar> PostureBar;

private:
    UFUNCTION()
    void HandlePawnChanged(APawn* OldPawn, APawn* NewPawn);

    UFUNCTION()
    void HandlePawnControllerChanged(APawn* Pawn, AController* Controller);

    void TryBindAttributes();
    void CheckAttributeSetReady();
    void UnbindAttributes();
    void HandleAttributeChanged(const FOnAttributeChangeData& Change);
    void RefreshBars();

    TWeakObjectPtr<APlayerController> ObservedController;
    TWeakObjectPtr<UGameInstance> ObservedGameInstance;
    TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
    TWeakObjectPtr<UAbilitySystemComponent> PendingASC;
    FDelegateHandle StartupDataHandle;
    TMap<FGameplayAttribute, FDelegateHandle> AttributeHandles;
    FTimerHandle AttributeReadyTimer;
};
