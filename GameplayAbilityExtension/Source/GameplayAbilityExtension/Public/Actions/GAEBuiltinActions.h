#pragma once

#include "Actions/GAEAction.h"
#include "Core/GAEValue.h"
#include "GAEBuiltinActions.generated.h"

class UAnimMontage;
class AActor;

UCLASS(meta=(DisplayName="Wait"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_Wait : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGAEFloatValue Duration = {EGAEValueSource::Constant, 0.2};
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;

private:
    UFUNCTION()
    void OnFinished();
};

UENUM(BlueprintType)
enum class EGAEMontageCompletion : uint8
{
    Completed, BlendOut
};

UCLASS(meta=(DisplayName="Play Montage"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_PlayMontage : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    TObjectPtr<UAnimMontage> Montage = nullptr;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGAEFloatValue PlayRate = {EGAEValueSource::Constant, 1.0};
    UPROPERTY(EditAnywhere, Category="Configuration")
    FName StartSection;
    UPROPERTY(EditAnywhere, Category="Configuration", meta=(ClampMin="0"))
    float StartTimeSeconds = 0.f;
    UPROPERTY(EditAnywhere, Category="Configuration", meta=(ClampMin="0"))
    float AnimRootMotionTranslationScale = 1.f;
    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEMontageCompletion Completion = EGAEMontageCompletion::Completed;
    // Required to get an interruption result after blend-out in Completed mode.
    UPROPERTY(EditAnywhere, Category="Configuration", meta=(EditCondition="Completion == EGAEMontageCompletion::BlendOut"))
    bool bAllowInterruptAfterBlendOut = true;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;

protected:
    virtual void OnMontageCompleted();

private:
    UFUNCTION()
    void OnCompleted();

    UFUNCTION()
    void OnBlendOut();

    UFUNCTION()
    void OnInterrupted();

    int32 MontageInstanceId = INDEX_NONE;
};

UCLASS(meta=(DisplayName="Apply Gameplay Effect"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_ApplyGameplayEffect : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    TSubclassOf<UGameplayEffect> Effect;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGAEFloatValue Level = {EGAEValueSource::Constant, 1.0};
    UPROPERTY(EditAnywhere, Category="Configuration")
    bool bRemoveOnExit = true;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};

UCLASS(meta=(DisplayName="Add Loose Tags"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_AddLooseTags : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayTagContainer Tags;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};

UCLASS(meta=(DisplayName="Commit Ability"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_CommitAbility : public UGAEAction
{
    GENERATED_BODY()
public:
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};

UCLASS(meta=(DisplayName="Send Gameplay Event"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_SendGameplayEvent : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayTag Tag;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGAEFloatValue Magnitude;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};

UENUM(BlueprintType)
enum class EGAEActionPhase : uint8
{
    OnEnter, OnEvent, OnExit
};

UENUM()
enum class EGAEActionTiming : uint8
{
    OnEnter, OnEvent
};

UCLASS(meta=(DisplayName="Apply Gameplay Effects To Event Targets"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_ApplyGameplayEffectsToEventTargets : public UGAEAction
{
    GENERATED_BODY()
public:
    UGAEAction_ApplyGameplayEffectsToEventTargets();

    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEActionTiming Timing = EGAEActionTiming::OnEnter;
    UPROPERTY(EditAnywhere, Category="Configuration")
    TArray<TSubclassOf<UGameplayEffect>> Effects;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGAEFloatValue Level = {EGAEValueSource::Constant, 1.0};
    UPROPERTY(EditAnywhere, Category="Configuration")
    TMap<FGameplayTag, FGAEFloatValue> SetByCaller;

    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnEvent_Implementation(const FGAEExecutionContext& Context) override;

private:
    void Apply(const FGAEExecutionContext& Context);
};

UENUM()
enum class EGAEMontageCommand : uint8
{
    JumpToSection, SetNextSection, SetPlayRate
};

UCLASS(meta=(DisplayName="Control Montage"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_ControlMontage : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEActionTiming Timing = EGAEActionTiming::OnEnter;
    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEMontageCommand Command = EGAEMontageCommand::JumpToSection;
    UPROPERTY(EditAnywhere, Category="Configuration", meta=(EditCondition="Command == EGAEMontageCommand::SetNextSection", EditConditionHides))
    FName FromSection;
    UPROPERTY(EditAnywhere, Category="Configuration", meta=(EditCondition="Command != EGAEMontageCommand::SetPlayRate", EditConditionHides))
    FName Section;
    UPROPERTY(EditAnywhere, Category="Configuration", meta=(EditCondition="Command == EGAEMontageCommand::SetPlayRate", EditConditionHides))
    FGAEFloatValue PlayRate = {EGAEValueSource::Constant, 1.0};

    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnEvent_Implementation(const FGAEExecutionContext& Context) override;

private:
    void Execute(const FGAEExecutionContext& Context);
};

UCLASS(meta=(DisplayName="Broadcast Gameplay Message"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_BroadcastGameplayMessage : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayTag Channel;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FInstancedStruct Message;
    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEActionPhase Phase = EGAEActionPhase::OnEnter;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnEvent_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;

private:
    bool Broadcast(const FGAEExecutionContext& Context) const;
};

UCLASS(meta=(DisplayName="Gameplay Cue"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_GameplayCue : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration", meta=(Categories="GameplayCue"))
    FGameplayTag CueTag;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};

UCLASS(meta=(DisplayName="Spawn Actor / Projectile"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_SpawnActor : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    TSubclassOf<AActor> ActorClass;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FTransform RelativeTransform;
    UPROPERTY(EditAnywhere, Category="Configuration")
    bool bAllowClientCosmetic = false;
    UPROPERTY(EditAnywhere, Category="Configuration")
    bool bDestroyOnExit = false;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
    virtual void OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason) override;

private:
    UPROPERTY(Transient)
    TWeakObjectPtr<AActor> Spawned;
};

UCLASS(meta=(DisplayName="Set Variable"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_SetVariable : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FName Variable;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGAEFloatValue Value;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};

UCLASS(meta=(DisplayName="Debug Log"))
class GAMEPLAYABILITYEXTENSION_API UGAEAction_DebugLog : public UGAEAction
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FString Message;
    virtual void OnEnter_Implementation(const FGAEExecutionContext& Context) override;
};
