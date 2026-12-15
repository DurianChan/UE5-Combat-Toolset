#pragma once

#include "AbilitySystemComponent.h"
#include "GenericTeamAgentInterface.h"
#include "Hitbox/CTHitboxTypes.h"
#include "TimerManager.h"
#include "Defense/CTDefenseTypes.h"
#include "CTAbilitySystemComponent.generated.h"

namespace CTLife { struct FVisual; }
class UCTAbilitySet;
class UCameraShakeAsset;

USTRUCT()
struct FCTLifeVisual
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<class UMaterialInterface> Material;
    UPROPERTY()
    double Start = 0;
    UPROPERTY()
    float Duration = 0;
    UPROPERTY()
    bool bForming = false;
    UPROPERTY()
    TObjectPtr<UAnimMontage> DownedMontage;
};

USTRUCT()
struct FCTDeferredHitReaction
{
    GENERATED_BODY()

    UPROPERTY()
    FGameplayAbilitySpecHandle Handle;
    UPROPERTY()
    FPredictionKey Key;
    UPROPERTY()
    FGameplayEventData Event;
    bool bInputPressed = false;
};

UCLASS(ClassGroup=(Combat), Blueprintable, meta=(BlueprintSpawnableComponent))
class COMBATTOOLSET_API UCTAbilitySystemComponent : public UAbilitySystemComponent
{
    GENERATED_BODY()

public:
    UCTAbilitySystemComponent();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Combat Toolset|Execution", meta=(RowType="/Script/CombatToolset.CTExecutionRow"))
    FDataTableRowHandle Execution;

    static constexpr float ExecutionRange = 200.f;
    bool IsExecutionCandidate(const AActor* Attacker) const;
    bool TryExecuteAI(AActor* Victim);
    bool IsExecuting() const { return bExecuting; }
    void ResumeStaggerLoop();
    void NotifyConfirmedHit(AActor* Attacker, const FCTHitReactionParams& Params, FVector Origin, bool bServer, bool bDirectMelee = false);
    void NotifyDeath(const FGameplayEffectContextHandle& Cause);
    bool FinishDeferredCounterDeath(FGameplayTag DownedTag);
    UFUNCTION(NetMulticast, Reliable)
    void MulticastCounterHitStop(AActor* Defender, UCameraShakeAsset* Shake, float ShakeScale);
    UFUNCTION(Client, Reliable)
    void ClientAbortCounter();
    void UpdateArmorWindow(const UObject* Notify, const UAnimSequenceBase* Animation, int32 Playback,
        TSubclassOf<UGameplayEffect> Effect, bool bBegin);
    void FlushHitReports();

    void QueueHitReport(const FCTHitReport& Report);
    void ApplyHitStop(float Seconds, int32 ExpectedMontageInstance = INDEX_NONE);

    UFUNCTION(Server, Reliable)
    void ServerReportHits(const TArray<FCTHitReport>& Reports);

    UFUNCTION(NetMulticast, Unreliable)
    void MulticastHitCue(AActor* Target, FGameplayTag Tag, const FGameplayCueParameters& Cue, APawn* Reporter);

    UFUNCTION(NetMulticast, Reliable)
    void MulticastTargetArea(AActor* Attacker, UAnimSequenceBase* Animation, int32 HitIndex, const FCTAreaQuery& Area,
        FVector_NetQuantize Center, FRotator Rotation, int64 SourceSerial);

    FSimpleMulticastDelegate OnStartupDataApplied;

    UPROPERTY(EditAnywhere, Replicated, Category="Combat Toolset|Team")
    FGenericTeamId TeamId = FGenericTeamId::NoTeam;

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;

    // Startup grants belong to this ASC and survive avatar changes.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat Toolset|Startup")
    TObjectPtr<UCTAbilitySet> StartupAbilitySet;


    UFUNCTION(BlueprintCallable, Category="Combat Toolset|Ability System")
    void InitializeAbilitySystem(AActor* InOwnerActor, AActor* InAvatarActor);

    UFUNCTION(BlueprintCallable, Category="Combat Toolset|Input")
    void AbilityInputTagPressed(FGameplayTag InputTag);

    UFUNCTION(BlueprintCallable, Category="Combat Toolset|Input")
    void AbilityInputTagReleased(FGameplayTag InputTag);

    bool IsInputTagHeld(FGameplayTag InputTag) const { return HeldInputTags.HasTagExact(InputTag); }
    void SetInputTagHeld(FGameplayTag InputTag, bool bHeld);
    double GetLastBlockReleasedTime() const { return LastBlockReleasedAt; }
    double GetGuardBrokenUntil() const { return GuardBrokenUntil; }
    void SetGuardBrokenUntil(double Time) { GuardBrokenUntil = Time; }

    virtual void InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor) override;

protected:
    virtual void BeginPlay() override;
    virtual void OnRegister() override;
    virtual void OnUnregister() override;
    virtual void InternalServerTryActivateAbility(FGameplayAbilitySpecHandle Handle, bool bInputPressed,
        const FPredictionKey& Key, const FGameplayEventData* Event) override;

private:
    void RefreshFinishTip(FGameplayTag Tag, int32 Count);
    void OnStaggerChanged(FGameplayTag Tag, int32 Count);
    FCTCounterControlLock StaggerControl;
    TWeakObjectPtr<UAnimMontage> ResumedLoop;
    FDelegateHandle StaggerChanged;
    TWeakObjectPtr<class UWidgetComponent> FinishTip;
    UCTAbilitySystemComponent* FindExecutionTarget(AActor* Required = nullptr) const;
    void StartExecution(AActor* Victim, UCTAbilitySystemComponent* Target);
    UFUNCTION(Server, Reliable)
    void ServerExecute(AActor* Victim);
    UFUNCTION(NetMulticast, Reliable)
    void MulticastExecute(ACharacter* Victim, FVector_NetQuantize100 Goal, float Yaw, UDataTable* Table, FName RowName);
    UPROPERTY(Transient)
    FCTExecutionRow ActiveExecution;
    void UpdateExecutionAlignment(TWeakObjectPtr<UCTAbilitySystemComponent> WeakTarget, double At,
        FTransform Start, FVector Goal, FQuat Facing, float Yaw);
    void FinishExecutionVictim();
    void ExecutionImpact();
    friend class UCTCombatAttributes;
    friend class UCTGA_ParriedReaction;
    void ApplyPairedImpact(UAbilitySystemComponent& Source, TSubclassOf<UGameplayEffect> Effect,
        float HealthDamage, float PostureDamage = 0.f);
    // Only valid during the synchronous, authoritative hit of a paired animation.
    const FGameplayEffectSpec* PairedImpactSpec = nullptr;
    FTimerHandle SwingTimer;
    FTimerHandle FallTimer;
    void PlayExecution(ACharacter* Victim);
    void StopExecutionCamera();
    TSharedPtr<struct FCTPairShot> ExecutionShot;
    FTimerHandle AlignmentTimer;
    FTimerHandle ShotTimer;
    FTimerHandle ImpactTimer;
    void ReleaseExecution();
    FCTCounterControlLock ExecutionControl;
    TWeakObjectPtr<class UCTLockOnComponent> ExecutionVictimLock;
    FTimerHandle ExecutionTimer;
    TWeakObjectPtr<ACharacter> ExecutionPeer;
    bool bExecuting = false;
    UFUNCTION(Client, Reliable)
    void ClientHitReact(const FGameplayEventData& Event);

    void ResumePendingHitReactions();
    bool HasPendingVictimHit() const;
    void OnArmorAbilityEnded(const FAbilityEndedData& Ended);
    friend class UCTGA_Respawn;
    FTimerHandle LifeTimer;
    FTimerHandle VisualTimer;
    TSharedPtr<CTLife::FVisual> ActiveVisual;
    UPROPERTY(ReplicatedUsing=OnRep_LifeVisual)
    FCTLifeVisual LifeVisual;
    UFUNCTION()
    void OnRep_LifeVisual();
    void FinishDeath();
    void GrantPlayerRespawn();
public:
    void BeginLifeVisual(UMaterialInterface* Material, float Delay, float Duration, bool bForming);
private:
    void OnDeadTagChanged(FGameplayTag Tag, int32 Count);
    void RestoreHitStop();
    void TryGrantStartupAbilitySet();
    void RouteInputTag(FGameplayTag InputTag, bool bPressed);

    bool bStartupDataApplied = false;
    bool bStartupAbilitiesGranted = false;
    bool bGrantingStartup = false;
    FGameplayTagContainer HeldInputTags;
    double LastBlockReleasedAt = -1.e10;
    double GuardBrokenUntil = 0.0;
    UPROPERTY(Transient)
    FGameplayEffectContextHandle PendingCounterDeath;
    UFUNCTION(Server, Reliable)
    void ServerSetBlockInputHeld(bool bHeld);
    struct FArmorWindow
    {
        TWeakObjectPtr<const UObject> Notify;
        TWeakObjectPtr<UGameplayAbility> Ability;
        int32 Playback = INDEX_NONE;
        FActiveGameplayEffectHandle Effect;
    };
    TArray<FArmorWindow> ArmorWindows;
    FDelegateHandle ArmorAbilityEnded;
    FDelegateHandle DeadTagChanged;
    UPROPERTY()
    TArray<FCTHitReport> QueuedHits;
    UPROPERTY()
    TArray<FCTDeferredHitReaction> DeferredHitReactions;
    FTimerHandle ReportTimer;
    FTimerHandle HitStopTimer;
    double HitStopStartedAt = 0.;
    double HitStopEndsAt = 0.;
    int32 StoppedMontageInstance = INDEX_NONE;
    float OriginalMontageRate = 1.f;
};
