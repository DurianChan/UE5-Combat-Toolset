#pragma once

#include "Ability/GAEGameplayAbility.h"
#include "Dodge/CTDodgeTypes.h"
#include "Engine/NetSerialization.h"
#include "Input/CTInputEventPayloadProvider.h"
#include "CTGA_Dodge.generated.h"

USTRUCT()
struct COMBATTOOLSET_API FCTDodgeInputTargetData : public FGameplayAbilityTargetData
{
    GENERATED_BODY()

    UPROPERTY()
    FVector_NetQuantizeNormal MoveInput = FVector::ZeroVector;

    UPROPERTY()
    float FacingYaw = 0.f;

    UPROPERTY()
    bool bStrafe = false;

    virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
    bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
    bool IsValidInput() const;
    static const FCTDodgeInputTargetData* Find(const FGameplayEventData* Payload);
};

template<>
struct TStructOpsTypeTraits<FCTDodgeInputTargetData> : TStructOpsTypeTraitsBase2<FCTDodgeInputTargetData>
{
    enum { WithNetSerializer = true, WithCopy = true };
};

UCLASS(Abstract, Blueprintable, meta=(DisplayName="GA Dodge"))
class COMBATTOOLSET_API UCTGA_Dodge : public UGAEGameplayAbility, public ICTInputEventPayloadProvider
{
    GENERATED_BODY()
public:
    UCTGA_Dodge();

    UPROPERTY(EditDefaultsOnly, Category="Dodge", meta=(ClampMin="0.01"))
    float PlayRate = 1.f;

    UPROPERTY(EditDefaultsOnly, Category="Dodge", meta=(ClampMin="0", ClampMax="1"))
    float InputDeadZone = 0.1f;

    UPROPERTY(EditDefaultsOnly, Category="Dodge")
    TArray<TSubclassOf<UGameplayEffect>> CommitEffects;

    UFUNCTION(BlueprintNativeEvent, Category="Dodge")
    bool IsStrafing(const AActor* Avatar) const;

    static ECTDodgeDirection ResolveDirection(FVector2D MoveInput, float FacingYaw, bool bStrafe, float DeadZone);

    virtual void BuildInputEventPayload(const FGameplayAbilityActorInfo& Info, FGameplayEventData& Payload) const override;
    virtual bool CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
        FGameplayTagContainer* RelevantTags) const override;
    virtual bool ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* Info, const FGameplayEventData* Payload) const override;
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData) override;
    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

    void UpdateWindow(const UAnimSequenceBase* Animation, int32 PlaybackId, ECTDodgeWindow Window, bool bBegin);

private:
    friend class UCTAction_PlayDodge;

    void ClearDodgeTags();
    void SetDodgeTag(FGameplayTag Tag, bool& bOwned, bool bEnable);

    UPROPERTY(Transient)
    TObjectPtr<UAnimMontage> ActiveMontage;
    int32 ActivePlaybackId = INDEX_NONE;
    int32 InvulnerableWindows = 0;
    int32 CancelableWindows = 0;
    bool bOwnsInvulnerableTag = false;
    bool bOwnsLockedTag = false;
};
