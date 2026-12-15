// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "Blueprint/UserWidget.h"
#include "CTCharacterInfoWidget.generated.h"

struct FOnAttributeChangeData;
class UProgressBar;

/**
 *
 */
UCLASS()
class COMBATTOOLSET_API UCTCharacterInfoWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable)
	void InitInfoWidget(const ACharacter* InCharacter);

	UFUNCTION(BlueprintImplementableEvent, Category="Combat Toolset|UI")
	void OnAttributeRefreshed(float HealthPercent, float PosturePercent);

protected:

	void HandleAttributeChanged(const FOnAttributeChangeData& Change);

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget))
	TObjectPtr<UProgressBar> HealthBar;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget))
	TObjectPtr<UProgressBar> PostureBar;

private:

	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	TWeakObjectPtr<UAbilitySystemComponent> PendingASC;
	TMap<FGameplayAttribute, FDelegateHandle> AttributeHandles;
};
