#pragma once

#include "Ability/GAEGameplayAbility.h"
#include "Actions/GAEBuiltinActions.h"
#include "TimerManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HitReact/CTHitReactor.h"
#include "CTGA_HitReact.generated.h"

UCLASS()
class COMBATTOOLSET_API UCTGA_HitReact : public UGAEGameplayAbility, public ICTHitReactor
{
    GENERATED_BODY()

public:
    UCTGA_HitReact();
    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEnd, bool bCancelled) override;
    virtual FCTHitReactTargetData BuildHitReaction_Implementation(AActor* Victim,
        const FCTHitReactionParams& Params, FVector SourceLocation) const override;
    virtual bool ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* Info, const FGameplayEventData* Payload) const override;
    void OpenCancelWindow(const UAnimSequenceBase* Animation, int32 Playback);
    static ECTHitDirection ResolveDirection(float VictimYaw, FVector TowardSource);
    static bool CanReact(ECTHitReactLevel Incoming, const FGameplayTagContainer& Tags);

#if WITH_EDITORONLY_DATA
    UPROPERTY()
    TObjectPtr<class UCTHitReactionSet> DefaultReactionSet;
#endif

private:
    friend class UCTAction_PlayHitReact;
    UPROPERTY()
    TObjectPtr<UGAEStateMachineDefinition> NativeMachine;
    virtual const UGAEStateMachineDefinition* ResolveStateMachineDefinition() const override;
    TWeakObjectPtr<class UCTAction_PlayHitReact> ActiveAction;
};

UCLASS()
class COMBATTOOLSET_API UCTAction_PlayHitReact : public UGAEAction_PlayMontage
{
    GENERATED_BODY()

public:
    UCTAction_PlayHitReact();
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;
    void OpenCancelWindow(const UAnimSequenceBase* Animation, int32 Playback);

private:
    void BeginKnockback();
    FTransform ComposeKnockback(const FTransform& RootMotion, UCharacterMovementComponent* Movement, float DeltaSeconds);
    FOnProcessRootMotion PreviousPostConvert;
    TWeakObjectPtr<UCharacterMovementComponent> KnockbackMovement;
    FCTHitReactTargetData Reaction;
    TWeakObjectPtr<UCTGA_HitReact> Ability;
    int32 PlaybackId = INDEX_NONE;
    FTimerHandle Delay;
};

UCLASS()
class COMBATTOOLSET_API UCTGA_Death : public UGameplayAbility
{
    GENERATED_BODY()

public:
    UCTGA_Death();
    void CompleteDeath() { K2_EndAbility(); }
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
        FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData) override;
    static void DisableBody(AActor* Avatar);

#if WITH_EDITORONLY_DATA
    UPROPERTY()
    TObjectPtr<class UCTHitReactionSet> DefaultReactionSet;
#endif
    UPROPERTY(EditDefaultsOnly, Category="Death")
    TSubclassOf<UGameplayEffect> DeathEffect;

    UPROPERTY(EditDefaultsOnly, Category="Death", meta=(ClampMin="0"))
    float BodyDelay = 2.f;

    UPROPERTY(EditDefaultsOnly, Category="Death", meta=(ClampMin="0.1"))
    float DissolveDuration = 1.6f;

    UPROPERTY(EditDefaultsOnly, Category="Death")
    TObjectPtr<class UMaterialInterface> DissolveMaterial;

    UPROPERTY(EditDefaultsOnly, Category="Death")
    TSubclassOf<class UCTGA_Respawn> PlayerRespawnAbility;
};
