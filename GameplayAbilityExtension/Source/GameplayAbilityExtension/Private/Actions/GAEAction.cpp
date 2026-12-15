#include "Actions/GAEAction.h"

#include "Ability/GAEGameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "Core/GAEValue.h"
#include "GameFramework/Actor.h"
#include "UObject/UnrealType.h"

namespace
{
bool IsUnsignedNumber(const FNumericProperty& Property)
{
    return Property.IsA<FByteProperty>() || Property.IsA<FUInt16Property>() ||
        Property.IsA<FUInt32Property>() || Property.IsA<FUInt64Property>();
}
}

UGAEGameplayAbility* UGAEAction::GetAbility() const
{
    return GetTypedOuter<UGAEGameplayAbility>();
}

UWorld* UGAEAction::GetWorld() const
{
    const UGAEGameplayAbility* Ability = GetAbility();
    return Ability && !Ability->IsTemplate() ? Ability->GetWorld() : nullptr;
}

bool UGAEAction::CanRun(const FGAEExecutionContext& Context) const
{
    const FGameplayAbilityActorInfo* Info = Context.GetActorInfo();
    if (!bEnabled || !Info)
    {
        return false;
    }
    const bool bServer = Info->IsNetAuthority();
    const bool bClient = Info->IsLocallyControlled();
    return ((bServer && bRunOnServer) || (bClient && bRunOnClient)) && ExecutionConditions.Evaluate(Context);
}

void UGAEAction::Enter(const FGAEExecutionContext& Context)
{
    ++EntrySerial;
    bEntered = true;
    OnEnter(Context);
}

void UGAEAction::Exit(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    if (!bEntered)
    {
        return;
    }
    bEntered = false;
    OnExit(Context, Reason);
    for (UAbilityTask* Task : Tasks)
    {
        if (IsValid(Task))
        {
            Task->EndTask();
        }
    }
    Tasks.Reset();
    if (UAbilitySystemComponent* ASC = Context.ASC)
    {
        for (const FActiveGameplayEffectHandle& Effect : Effects)
        {
            ASC->RemoveActiveGameplayEffect(Effect, 1);
        }
        for (const TPair<FGameplayTag, int32>& Tag : TagCounts)
        {
            ASC->RemoveLooseGameplayTag(Tag.Key, Tag.Value);
        }
    }
    Effects.Reset();
    TagCounts.Reset();
}

void UGAEAction::FinishAction(EGAEResult Result)
{
    if (bEntered && Result != EGAEResult::Any)
    {
        if (UGAEGameplayAbility* Ability = GetAbility())
        {
            Ability->Machine.Finish(*this, Result);
        }
    }
}

void UGAEAction::PostEvent(const FGAEEvent& Event)
{
    if (UGAEGameplayAbility* Ability = GetAbility())
    {
        Ability->PostStateMachineEvent(Event);
    }
}

void UGAEAction::TrackTask(UAbilityTask* Task)
{
    if (IsValid(Task) && bEntered)
    {
        Tasks.AddUnique(Task);
    }
}

FActiveGameplayEffectHandle UGAEAction::ApplyEffectScoped(TSubclassOf<UGameplayEffect> Effect, float Level)
{
    UGAEGameplayAbility* Ability = GetAbility();
    UAbilitySystemComponent* ASC = Ability ? Ability->GetAbilitySystemComponentFromActorInfo() : nullptr;
    if (!bEntered || !ASC || !Effect)
    {
        return {};
    }

    const uint64 Serial = EntrySerial;
    const FGameplayEffectSpecHandle Spec = Ability->MakeOutgoingGameplayEffectSpec(Effect, Level);
    if (!Spec.IsValid())
    {
        return {};
    }
    const FActiveGameplayEffectHandle Handle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data, ASC->GetPredictionKeyForNewAction());
    if (Handle.IsValid())
    {
        if (bEntered && EntrySerial == Serial)
        {
            Effects.Add(Handle);
        }
        else
        {
            ASC->RemoveActiveGameplayEffect(Handle, 1);
        }
    }
    return Handle;
}

void UGAEAction::AddTagsScoped(FGameplayTagContainer Tags)
{
    UGAEGameplayAbility* Ability = GetAbility();
    UAbilitySystemComponent* ASC = Ability ? Ability->GetAbilitySystemComponentFromActorInfo() : nullptr;
    if (!ASC)
    {
        return;
    }
    const uint64 Serial = EntrySerial;
    for (const FGameplayTag& Tag : Tags)
    {
        if (!bEntered || EntrySerial != Serial)
        {
            break;
        }
        ++TagCounts.FindOrAdd(Tag);
        ASC->AddLooseGameplayTag(Tag);
    }
}

void UGAEAction::RemoveTagScoped(FGameplayTag Tag)
{
    int32* Count = TagCounts.Find(Tag);
    if (!Count || *Count <= 0)
    {
        return;
    }
    if (--*Count == 0)
    {
        TagCounts.Remove(Tag);
    }
    UGAEGameplayAbility* Ability = GetAbility();
    if (UAbilitySystemComponent* ASC = Ability ? Ability->GetAbilitySystemComponentFromActorInfo() : nullptr)
    {
        ASC->RemoveLooseGameplayTag(Tag);
    }
}

UObject* UGAEAction::GetAbilityVariables() const
{
    return GetAbility();
}

bool UGAEAction::ReadNumericVariable(FName Name, double& Value) const
{
    const UGAEGameplayAbility* Ability = GetAbility();
    return Ability && FGAEFloatValue::ReadNumeric(Ability->GetClass(), Ability, Name, Value);
}

bool UGAEAction::WriteNumericVariable(FName Name, double Value)
{
    UGAEGameplayAbility* Ability = GetAbility();
    FProperty* Property = Ability ? FindFProperty<FProperty>(Ability->GetClass(), Name) : nullptr;
    if (!Property || !FMath::IsFinite(Value) || !Property->HasAnyPropertyFlags(CPF_BlueprintVisible | CPF_Edit) ||
        Property->HasAnyPropertyFlags(CPF_BlueprintReadOnly | CPF_EditConst))
    {
        return false;
    }
    if (FNumericProperty* Number = CastField<FNumericProperty>(Property))
    {
        void* Address = Number->ContainerPtrToValuePtr<void>(Ability);
        if (Number->IsFloatingPoint())
        {
            if (!Number->CanHoldValue(Value))
            {
                return false;
            }
            Number->SetFloatingPointPropertyValue(Address, Value);
        }
        else
        {
            if (IsUnsignedNumber(*Number))
            {
                if (Value < 0 || Value >= 18446744073709551616.0 || !Number->CanHoldValue(static_cast<uint64>(Value)))
                {
                    return false;
                }
                Number->SetIntPropertyValue(Address, static_cast<uint64>(Value));
            }
            else
            {
                if (Value < -9223372036854775808.0 || Value >= 9223372036854775808.0 ||
                    !Number->CanHoldValue(static_cast<int64>(Value)))
                {
                    return false;
                }
                Number->SetIntPropertyValue(Address, static_cast<int64>(Value));
            }
        }
        return true;
    }
    if (FBoolProperty* Boolean = CastField<FBoolProperty>(Property))
    {
        Boolean->SetPropertyValue_InContainer(Ability, Value != 0);
        return true;
    }
    return false;
}
