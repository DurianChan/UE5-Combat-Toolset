#pragma once

#include "Transitions/GAETransitionTrigger.h"
#include "GAEBuiltinTriggers.generated.h"

UCLASS(meta=(DisplayName="On State Completed"))
class GAMEPLAYABILITYEXTENSION_API UGAETrigger_StateCompleted : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEResult Result = EGAEResult::Any;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
    virtual bool Matches_Implementation(const FGAEExecutionContext& Context) const override;
};

UCLASS(meta=(DisplayName="On Action Finished"))
class GAMEPLAYABILITYEXTENSION_API UGAETrigger_ActionFinished : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGuid ActionId;
    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEResult Result = EGAEResult::Any;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
    virtual bool Matches_Implementation(const FGAEExecutionContext& Context) const override;
};

UCLASS(meta=(DisplayName="On Gameplay Event"))
class GAMEPLAYABILITYEXTENSION_API UGAETrigger_GameplayEvent : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayTag Tag;
    UPROPERTY(EditAnywhere, Category="Configuration")
    bool bMatchChildren = false;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
};

UENUM(BlueprintType)
enum class EGAEMessageFilter : uint8
{
    Any, Instigator, Target, Custom
};

UCLASS(meta=(DisplayName="On Gameplay Message"))
class GAMEPLAYABILITYEXTENSION_API UGAETrigger_GameplayMessage : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayTag Channel;
    UPROPERTY(EditAnywhere, Category="Configuration")
    bool bMatchChildren = false;
    UPROPERTY(EditAnywhere, Category="Configuration")
    TObjectPtr<UScriptStruct> MessageType = nullptr;
    UPROPERTY(EditAnywhere, Category="Configuration")
    EGAEMessageFilter Filter = EGAEMessageFilter::Any;
    UPROPERTY(EditAnywhere, Category="Configuration")
    FName SourceField;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
    virtual bool Matches_Implementation(const FGAEExecutionContext& Context) const override;

    UFUNCTION(BlueprintNativeEvent, Category="State Machine")
    bool MatchesSource(const FGAEExecutionContext& Context) const;
    virtual bool MatchesSource_Implementation(const FGAEExecutionContext& Context) const;
};

UCLASS(meta=(DisplayName="On Input"))
class GAMEPLAYABILITYEXTENSION_API UGAETrigger_Input : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    bool bPressed = true;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
};

UCLASS(meta=(DisplayName="On Tag Changed"))
class GAMEPLAYABILITYEXTENSION_API UGAETrigger_TagChanged : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayTag Tag;
    UPROPERTY(EditAnywhere, Category="Configuration")
    bool bAdded = true;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
};

UCLASS(meta=(DisplayName="On Attribute Changed"))
class GAMEPLAYABILITYEXTENSION_API UGAETrigger_AttributeChanged : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration")
    FGameplayAttribute Attribute;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
};

UCLASS(meta=(DisplayName="On Time Elapsed"))
class GAMEPLAYABILITYEXTENSION_API UGAETrigger_TimeElapsed : public UGAETransitionTrigger
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category="Configuration", meta=(ClampMin="0"))
    float Seconds = 0.2f;

    virtual TArray<FGAEEventInterest> GetInterests_Implementation() const override;
};
