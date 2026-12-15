#pragma once

#include "AttributeSet.h"
#include "CTCombatAttributes.generated.h"

UCLASS()
class COMBATTOOLSET_API UCTCombatAttributes : public UAttributeSet
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_Health, Category="Combat")
    FGameplayAttributeData Health = 100.f;
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UCTCombatAttributes, Health)

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_MaxHealth, Category="Combat")
    FGameplayAttributeData MaxHealth = 100.f;
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UCTCombatAttributes, MaxHealth)

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_AttackPower, Category="Combat")
    FGameplayAttributeData AttackPower = 10.f;
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UCTCombatAttributes, AttackPower)

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_AttackSpeed, Category="Combat")
    FGameplayAttributeData AttackSpeed = 1.f;
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UCTCombatAttributes, AttackSpeed)

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_Posture, Category="Combat")
    FGameplayAttributeData Posture = 100.f;
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UCTCombatAttributes, Posture)

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_MaxPosture, Category="Combat")
    FGameplayAttributeData MaxPosture = 100.f;
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UCTCombatAttributes, MaxPosture)

    virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
    virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
    virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;
    virtual bool PreGameplayEffectExecute(FGameplayEffectModCallbackData& Data) override;
    virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;

private:
    float HealthBeforeExecute = 0.f;
    float PostureBeforeExecute = 0.f;
    void ClampAttribute(const FGameplayAttribute& Attribute, float& Value) const;

    UFUNCTION()
    void OnRep_Posture(const FGameplayAttributeData& Previous);
    UFUNCTION()
    void OnRep_MaxPosture(const FGameplayAttributeData& Previous);
    UFUNCTION()
    void OnRep_Health(const FGameplayAttributeData& Previous);
    UFUNCTION()
    void OnRep_MaxHealth(const FGameplayAttributeData& Previous);
    UFUNCTION()
    void OnRep_AttackPower(const FGameplayAttributeData& Previous);
    UFUNCTION()
    void OnRep_AttackSpeed(const FGameplayAttributeData& Previous);
};
