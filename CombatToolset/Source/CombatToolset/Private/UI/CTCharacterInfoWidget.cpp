// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/CTCharacterInfoWidget.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/CTCombatAttributes.h"
#include "Components/ProgressBar.h"
#include "GameFramework/Character.h"

namespace
{
	float GetPercent(const UAbilitySystemComponent* ASC, const FGameplayAttribute& Current, const FGameplayAttribute& Max)
	{
		const float Cap = ASC ? ASC->GetNumericAttribute(Max) : 0.f;
		return Cap > 0.f ? FMath::Clamp(ASC->GetNumericAttribute(Current) / Cap, 0.f, 1.f) : 0.f;
	}
}

void UCTCharacterInfoWidget::InitInfoWidget(const ACharacter* InCharacter)
{
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InCharacter);
	if (!ASC)
	{
		return;
	}

	if (ASC && ASC->GetSet<UCTCombatAttributes>())
	{
		BoundASC = ASC;
		const FGameplayAttribute Attributes[] = {
			UCTCombatAttributes::GetHealthAttribute(), UCTCombatAttributes::GetMaxHealthAttribute(),
			UCTCombatAttributes::GetPostureAttribute(), UCTCombatAttributes::GetMaxPostureAttribute()
		};
		for (const FGameplayAttribute& Attribute : Attributes)
		{
			AttributeHandles.Add(Attribute, ASC->GetGameplayAttributeValueChangeDelegate(Attribute).AddUObject(this, &ThisClass::HandleAttributeChanged));
		}
	}
}

void UCTCharacterInfoWidget::HandleAttributeChanged(const FOnAttributeChangeData& Change)
{
	const UAbilitySystemComponent* ASC = BoundASC.Get();
	const float HealthPercent = GetPercent(ASC, UCTCombatAttributes::GetHealthAttribute(), UCTCombatAttributes::GetMaxHealthAttribute());
	const float PosturePercent = GetPercent(ASC, UCTCombatAttributes::GetPostureAttribute(), UCTCombatAttributes::GetMaxPostureAttribute());
	if (HealthBar)
	{
		HealthBar->SetPercent(HealthPercent);
	}
	if (PostureBar)
	{
		PostureBar->SetPercent(PosturePercent);
	}
	OnAttributeRefreshed(HealthPercent, PosturePercent);
}
