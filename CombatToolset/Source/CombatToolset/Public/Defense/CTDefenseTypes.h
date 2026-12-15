#pragma once

#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "CTDefenseTypes.generated.h"

class UAnimMontage;
class UCameraShakeAsset;
class ACharacter;
class APlayerController;
class UAnimSequence;
class UCameraRigAsset;
class USoundBase;
class UGameplayEffect;

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTExecutionRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
    TObjectPtr<UAnimSequence> AttackerAnimation;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
    TObjectPtr<UAnimSequence> VictimAnimation;
    /** Played only when the target survives the impact. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
    TObjectPtr<UAnimMontage> GetUpMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Alignment", meta=(ClampMin="0", Units="cm"))
    float AlignDistance = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Alignment", meta=(Units="deg"))
    float AlignYawOffset = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Alignment", meta=(ClampMin="0", Units="s"))
    float AlignDuration = .1f;

    /** Seconds from the start of the paired animations, after alignment. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage", meta=(ClampMin="0", Units="s"))
    float ImpactTime = .52f;
    /** Flat damage. The default effect bypasses the ordinary stagger damage bonus. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage", meta=(ClampMin="0"))
    float HealthDamage = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
    TSubclassOf<UGameplayEffect> DamageEffect;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera")
    TObjectPtr<UCameraRigAsset> CameraRig;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera")
    TObjectPtr<UCameraShakeAsset> ImpactCameraShake;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(ClampMin="0"))
    float ImpactShakeScale = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(ClampMin="0", Units="s"))
    float CameraExitLead = .3f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio")
    TObjectPtr<USoundBase> StartSound;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio")
    TObjectPtr<USoundBase> SwingSound;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio", meta=(ClampMin="0", Units="s"))
    float SwingTime = .36f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio")
    TObjectPtr<USoundBase> ImpactSound;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio")
    TObjectPtr<USoundBase> FallSound;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio", meta=(ClampMin="0", Units="s"))
    float FallTime = 1.82f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio", meta=(ClampMin="0", ClampMax="2"))
    float SoundVolume = .75f;
};

// Held by the attack action or by the victim ability across alignment, fall and recovery.
struct COMBATTOOLSET_API FCTCounterControlLock
{
    void Acquire(AActor* Avatar);
    void Release();

private:
    TWeakObjectPtr<ACharacter> Character;
    TWeakObjectPtr<APlayerController> InputOwner;
    TWeakObjectPtr<class UCTLockOnComponent> SuspendedLockOn;
    bool bControllerYaw = false;
    bool bOrientToMovement = false;
    bool bControllerDesired = false;
};

UENUM(BlueprintType)
enum class ECTDefenseResult : uint8 { None, Blocked, PerfectBlocked, GuardBroken, Parried };

UENUM(BlueprintType)
enum class ECTDefenseWindow : uint8 { PerfectBlock, Parry };

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTParryCounterRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Counter", meta=(Categories="Attack.Swing"))
    FGameplayTag SwingTag;
    UPROPERTY(EditAnywhere, Category="Counter", meta=(ClampMin="0"))
    float AlignDistance = 0.f;
    UPROPERTY(EditAnywhere, Category="Counter")
    float AlignYawOffset = 0.f;
    UPROPERTY(EditAnywhere, Category="Counter", meta=(ClampMin="0"))
    float HealthDamage = 40.f;
    /** Gameplay Cameras shake played on contact. None disables the impact shake. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera")
    TObjectPtr<UCameraShakeAsset> ImpactCameraShake;
    /** Local executing player's impact shake. Zero disables it. */
    UPROPERTY(EditAnywhere, Category="Camera", meta=(ClampMin="0", ClampMax="2"))
    float ImpactShakeScale = 1.f;
    UPROPERTY(EditAnywhere, Category="Counter", meta=(ClampMin="0"))
    float PostureDamage = 60.f;
    UPROPERTY(EditAnywhere, Category="Counter")
    bool bVictimEndsDown = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag AttackerTag;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag VictimTag;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation", meta=(Categories="Animation"))
    FGameplayTag GetUpTag;
    UPROPERTY(EditAnywhere, Category="Counter", meta=(ClampMin="0"))
    float Weight = 1.f;
};

USTRUCT()
struct COMBATTOOLSET_API FCTParryTargetData : public FGameplayAbilityTargetData
{
    GENERATED_BODY()

    UPROPERTY()
    FName CounterRow;
    UPROPERTY()
    FVector DefenderLocation = FVector::ZeroVector;
    UPROPERTY()
    float DefenderYaw = 0.f;

    virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
    bool NetSerialize(FArchive& Ar, UPackageMap*, bool& bSuccess)
    {
        Ar << CounterRow << DefenderLocation << DefenderYaw;
        bSuccess = !Ar.IsError();
        return true;
    }
};

template<>
struct TStructOpsTypeTraits<FCTParryTargetData> : public TStructOpsTypeTraitsBase2<FCTParryTargetData>
{
    enum { WithNetSerializer = true };
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTDefenseHitData : public FGameplayAbilityTargetData
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Defense")
    ECTDefenseResult Result = ECTDefenseResult::None;

    virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }
    bool NetSerialize(FArchive& Ar, UPackageMap*, bool& bSuccess)
    {
        Ar << Result;
        bSuccess = !Ar.IsError();
        return true;
    }
};

template<>
struct TStructOpsTypeTraits<FCTDefenseHitData> : public TStructOpsTypeTraitsBase2<FCTDefenseHitData>
{
    enum { WithNetSerializer = true };
};
