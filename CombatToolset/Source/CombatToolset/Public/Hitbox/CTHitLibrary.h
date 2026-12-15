#pragma once

#include "Hitbox/CTHitboxTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CTHitLibrary.generated.h"

class UAbilitySystemComponent;

struct FCTHitContext
{
    TWeakObjectPtr<AActor> Attacker;
    TWeakObjectPtr<AActor> Target;
    FHitResult Hit;
    const FCTHitPayload* Payload = nullptr;
    int32 HitCount = 1;
    float Falloff = 1.f;
    const FGameplayTagRequirements* TargetRequirements = nullptr;
    TOptional<FGenericTeamId> AttackerTeam;
    TWeakObjectPtr<AActor> Detector;
    TWeakObjectPtr<APawn> Reporter;
    TOptional<FVector> SourceLocation;
    bool bCheckInvulnerability = false;
    bool bApplyAttackerHitStop = true;
    int32 AttackerMontageInstance = INDEX_NONE;
    bool bDirectMelee = false;
    ECTHitSourceType SourceType = ECTHitSourceType::MeleeWindow;
    const FCTHitReport* DefenseReport = nullptr;
};

UCLASS()
class COMBATTOOLSET_API UCTHitLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    static const APawn* FindJudgePawn(const AActor* Attacker, const AActor* Target);
    static bool IsJudgedLocally(const AActor* Attacker, const AActor* Target);
    static bool IsHostOnly();
    static bool ShouldDetect(const AActor* Attacker, const AActor* Detector = nullptr);
    static void PlayHitCue(AActor* Target, FGameplayTag Tag, const FGameplayCueParameters& Cue);
    static bool ResolveHit(const FCTHitContext& Context);
    static ETeamAttitude::Type GetTeamAttitude(const AActor* A, const AActor* B);
    static FGenericTeamId GetTeam(const AActor* Actor);
    UFUNCTION(BlueprintPure, Category="Combat|Team")
    static int32 GetCombatTeamId(const AActor* Actor) { return GetTeam(Actor).GetId(); }
    UFUNCTION(BlueprintPure, Category="Combat|Team")
    static bool IsHostile(const AActor* A,const AActor* B) { return A && B && A!=B && GetTeamAttitude(A,B)==ETeamAttitude::Hostile; }
    static UAbilitySystemComponent* FindAbilitySystem(const AActor* Actor);
    static bool IsOwnedBy(const AActor* Actor, const AActor* Owner);
    static UAbilitySystemComponent* FindEligibleTarget(const FCTHitContext& Context);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Hitbox")
    static FCTHitPayload MakeHitPayload(AActor* Attacker, FGameplayEffectSpecHandle DamageSpec,
        FGameplayTag HitCue, FGameplayTagContainer AttackTags, int32 HitIndex = 0);
};
