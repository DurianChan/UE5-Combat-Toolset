#pragma once

#include "Ability/GAEGameplayAbility.h"
#include "Defense/CTDefenseTypes.h"
#include "CTGA_Defense.generated.h"

class UCTAction_PlayDefense;

UCLASS(Abstract)
class COMBATTOOLSET_API UCTGA_Defense : public UGAEGameplayAbility
{
    GENERATED_BODY()

public:
    void UpdateWindow(const UAnimSequenceBase* Animation, int32 Playback, ECTDefenseWindow Window, bool bBegin);

    // The counter table and other runtime-loaded content must travel with the ability in cooked builds.
    UPROPERTY()
    TArray<TObjectPtr<UObject>> DefenseAssets;

protected:
    void AddDefenseRestrictions();
    void AddEventTrigger(FGameplayTag Tag);

private:
    friend class UCTAction_PlayDefense;
    friend class UCTGA_Parry;

    TWeakObjectPtr<UCTAction_PlayDefense> ActiveAction;
};

UCLASS(Blueprintable)
class COMBATTOOLSET_API UCTGA_Block : public UCTGA_Defense
{
    GENERATED_BODY()

public:
    UCTGA_Block();
    virtual bool AcceptsInputTag(FGameplayTag InputTag) const override;
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;
    virtual bool CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* RelevantTags) const override;

    UPROPERTY(EditDefaultsOnly, Category="Defense", meta=(ClampMin="0"))
    float RepressLockout = .3f;

    bool bAllowPerfectBlock = true;
    bool bResumeBlock = false;
};

UCLASS(Blueprintable)
class COMBATTOOLSET_API UCTGA_Parry : public UCTGA_Defense
{
    GENERATED_BODY()

public:
    UCTGA_Parry();

    virtual bool CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* RelevantTags) const override;
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;

    void ConfirmParry();
    bool HasOpenWindow() const;

private:
    bool bSucceeded = false;
public:
    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEnd, bool bCancelled) override;
};

UCLASS(Blueprintable)
class COMBATTOOLSET_API UCTGA_ParriedReaction : public UCTGA_Defense
{
    GENERATED_BODY()

public:
    UCTGA_ParriedReaction();
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;
    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEnd, bool bCancelled) override;
    void ApplyCounterDamage();

    const FCTParryCounterRow* GetCounterRow() const { return CounterDefinition.VictimTag.IsValid() ? &CounterDefinition : nullptr; }
    const FCTParryTargetData& GetAlignmentData() const { return AlignmentData; }
    AActor* GetDefender() const { return Defender.Get(); }
    bool bAlignmentFailed = false;

private:
    UPROPERTY(Transient)
    FCTParryCounterRow CounterDefinition;
    FCTParryTargetData AlignmentData;
    TWeakObjectPtr<AActor> Defender;
    bool bDamageApplied = false;
    FCTCounterControlLock CounterControl;
    TWeakObjectPtr<class UCTLockOnComponent> VictimLockOn;
};

UCLASS(Blueprintable)
class COMBATTOOLSET_API UCTGA_Stagger : public UCTGA_Defense
{
    GENERATED_BODY()

public:
    UCTGA_Stagger();
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;

    UPROPERTY(EditDefaultsOnly, Category="Defense", meta=(ClampMin="0"))
    float StaggerDuration = 3.f;

    double StaggerEndsAt = 0.0;
};
