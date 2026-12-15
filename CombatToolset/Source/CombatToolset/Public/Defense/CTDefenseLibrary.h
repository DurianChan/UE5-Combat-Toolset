#pragma once

#include "Defense/CTDefenseTypes.h"
#include "Hitbox/CTHitData.h"

class UAbilitySystemComponent;
enum class ECTHitSourceType : uint8;
struct FCTHitReport;
struct FGameplayEventData;
struct FGameplayCueParameters;

namespace CTDefenseLibrary
{
    COMBATTOOLSET_API ECTDefenseResult ResolveDefense(const FGameplayTagContainer& DefenderTags, FVector DefenderLocation,
        FVector DefenderForward, float Posture, const FCTHitData& HitData, FVector SourceLocation,
        ECTHitSourceType SourceType, float GuardHalfAngle = 60.f);
    COMBATTOOLSET_API void ResolveDefense(const AActor* Defender, const FCTHitData& HitData, FVector SourceLocation, FCTHitReport& Report);
    COMBATTOOLSET_API FName SelectCounterRow(const UDataTable& Table, const FGameplayTagContainer& AttackTags, float RandomFraction);
    COMBATTOOLSET_API FTransform CalculateAlignment(FVector DefenderLocation, float DefenderYaw, float Distance, float YawOffset);
    COMBATTOOLSET_API TOptional<FTransform> FindAlignment(const AActor& Victim, const AActor& Defender, const FCTParryTargetData& Data,
        const FCTParryCounterRow& Row);

    FGameplayCueParameters MakeHeavyHitCue(AActor* Source, AActor& Victim);
    FGameplayEventData MakeCounterEvent(AActor* Defender, AActor* Victim, const FCTHitReport& Report);
    void PresentDefense(UAbilitySystemComponent& Defender, AActor* Attacker, const FCTHitData& HitData, const FCTHitReport& Report);
    void TryResumeGuard(AActor* Avatar);
    void RestoreBrokenPosture(UAbilitySystemComponent& Target);
    void TryStagger(UAbilitySystemComponent& Target);
    bool ApplyDefenseEffect(AActor* Source, UAbilitySystemComponent& Target, const TCHAR* EffectName,
        float PostureDamage = 0.f, float HealthDamage = 0.f);
    const FCTParryCounterRow* FindCounter(FName RowName);
}
