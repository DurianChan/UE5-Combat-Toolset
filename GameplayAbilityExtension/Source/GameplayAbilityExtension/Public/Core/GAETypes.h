#pragma once

#include "Abilities/GameplayAbilityTypes.h"
#include "AttributeSet.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "GAETypes.generated.h"

class AActor;
class UAbilitySystemComponent;
class UGAEGameplayAbility;

UENUM(BlueprintType)
enum class EGAEEventSource : uint8
{
    Manual, GameplayEvent, GameplayMessage, InputPressed, InputReleased, TagAdded, TagRemoved,
    Timer, ActionFinished, StateCompleted, StateEntered, StateExited, Tick, Transition, AttributeChanged
};

UENUM(BlueprintType)
enum class EGAEResult : uint8
{
    Any, Succeeded, Failed
};

UENUM(BlueprintType)
enum class EGAEExitReason : uint8
{
    Transition, Ended, Cancelled, Correction
};

UENUM(BlueprintType)
enum class EGAECompletionPolicy : uint8
{
    All, Any, Never
};

UENUM(BlueprintType)
enum class EGAETransitionNetMode : uint8
{
    Local, ServerAuthority, ClientPredicted
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEEventInterest
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event")
    EGAEEventSource Source = EGAEEventSource::Manual;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event")
    FGameplayTag Tag;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event")
    bool bMatchChildren = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event", meta=(ClampMin="0"))
    float Seconds = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event", meta=(EditCondition="Source == EGAEEventSource::AttributeChanged", EditConditionHides))
    FGameplayAttribute Attribute;

    bool Matches(const struct FGAEEvent& Event) const;
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEAttributeChangedPayload
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Event")
    FGameplayAttribute Attribute;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    float OldValue = 0;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    float NewValue = 0;
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEEvent
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event")
    EGAEEventSource Source = EGAEEventSource::Manual;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event")
    FGameplayTag Tag;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    bool bHasGameplayEvent = false;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    FGameplayEventData GameplayEvent;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Event")
    FInstancedStruct Payload;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    int64 Sequence = 0;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    FGuid ActionId;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    EGAEResult Result = EGAEResult::Any;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    float Seconds = 0;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    int32 StateIndex = INDEX_NONE;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    int32 TransitionIndex = INDEX_NONE;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    double TimeSeconds = 0;

    UPROPERTY(BlueprintReadOnly, Category="Event")
    EGAEExitReason ExitReason = EGAEExitReason::Transition;

    bool bGlobalTimer = false;
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEExecutionContext
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="State Machine")
    TObjectPtr<UGAEGameplayAbility> Ability = nullptr;

    UPROPERTY(BlueprintReadOnly, Category="State Machine")
    TObjectPtr<UAbilitySystemComponent> ASC = nullptr;

    UPROPERTY(BlueprintReadOnly, Category="State Machine")
    TObjectPtr<AActor> Avatar = nullptr;

    UPROPERTY(BlueprintReadOnly, Category="State Machine")
    FGameplayAbilitySpecHandle SpecHandle;

    UPROPERTY(BlueprintReadOnly, Category="State Machine")
    FGAEEvent Event;

    const FGameplayAbilityActorInfo* GetActorInfo() const;
};

USTRUCT(BlueprintType)
struct GAMEPLAYABILITYEXTENSION_API FGAEAbilityMessage
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Message")
    TObjectPtr<AActor> Instigator = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Message")
    TObjectPtr<AActor> Target = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Message")
    float Magnitude = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Message")
    FGameplayTagContainer Tags;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Message")
    FInstancedStruct Payload;
};
