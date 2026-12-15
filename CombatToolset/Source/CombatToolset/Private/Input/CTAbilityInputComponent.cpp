#include "Input/CTAbilityInputComponent.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Combo/CTGA_MeleeCombo.h"
#include "CTGameplayTags.h"
#include "Engine/DataTable.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Equipment/CTEquipmentComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "InputMappingContext.h"

namespace
{
UCTGA_MeleeCombo* FindActiveCombo(UCTAbilitySystemComponent& ASC)
{
    for (const FGameplayAbilitySpec& Spec : ASC.GetActivatableAbilities())
    {
        if (Spec.IsActive())
        {
            if (auto* Combo = Cast<UCTGA_MeleeCombo>(Spec.GetPrimaryInstance()))
            {
                return Combo;
            }
        }
    }
    return nullptr;
}

FGameplayTag ChargedInputFor(FGameplayTag Input)
{
    using namespace CTGameplayTags;
    if (Input == InputLight)
    {
        return InputChargedLight;
    }
    return Input == InputHeavy ? InputChargedHeavy.GetTag() : FGameplayTag();
}
}

void UCTAbilityInputComponent::BeginPlay()
{
    Super::BeginPlay();
    if (APawn* Pawn = Cast<APawn>(GetOwner()))
    {
        Pawn->ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::OnControllerChanged);
        OnControllerChanged(Pawn, nullptr, Pawn->GetController());
    }
}

void UCTAbilityInputComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (APawn* Pawn = Cast<APawn>(GetOwner()))
    {
        Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::OnControllerChanged);
    }
    UnbindInput();
    Super::EndPlay(Reason);
}

void UCTAbilityInputComponent::OnControllerChanged(APawn*, AController*, AController* NewController)
{
    APlayerController* PC = Cast<APlayerController>(NewController);
    if (Input && BoundController.Get() == PC)
    {
        return;
    }
    UnbindInput();
    UEnhancedInputLocalPlayerSubsystem* Subsystem =
        PC ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()) : nullptr;
    if (!Subsystem || !InputConfig)
    {
        return;
    }

    BoundController = PC;
    InputSubsystem = Subsystem;
    if (InputConfig->MappingContext && !Subsystem->HasMappingContext(InputConfig->MappingContext))
    {
        AddedContext = InputConfig->MappingContext;
        Subsystem->AddMappingContext(InputConfig->MappingContext, InputConfig->MappingPriority);
    }
    Input = NewObject<UEnhancedInputComponent>(GetOwner());
    Input->RegisterComponent();
    for (const FCTInputBinding& Binding : InputConfig->Bindings)
    {
        if (Binding.Action && Binding.InputTag.IsValid())
        {
            Input->BindAction(Binding.Action, ETriggerEvent::Started, this, &ThisClass::InputStarted,
                Binding.InputTag, Binding.ChargeThreshold);
            Input->BindAction(Binding.Action, ETriggerEvent::Completed, this, &ThisClass::InputEnded, Binding.InputTag, false);
            Input->BindAction(Binding.Action, ETriggerEvent::Canceled, this, &ThisClass::InputEnded, Binding.InputTag, true);
        }
    }
    PC->PushInputComponent(Input);
}

void UCTAbilityInputComponent::UnbindInput()
{
    ClearAttackPress(true);
    if (UCTAbilitySystemComponent* ASC = ResolveAbilitySystem())
    {
        for (const auto& Pair : HeldTags)
        {
            ASC->AbilityInputTagReleased(Pair.Key);
        }
        for (const auto& Pair : ChargedPresses)
        {
            if (auto* Combo = FindActiveCombo(*ASC))
            {
                Combo->CancelChargeInput(Pair.Value);
            }
            ASC->SetInputTagHeld(Pair.Value, false);
        }
    }
    ChargedPresses.Reset();
    HeldTags.Reset();
    if (Input)
    {
        if (APlayerController* PC = BoundController.Get())
        {
            PC->PopInputComponent(Input);
        }
        Input->DestroyComponent();
        Input = nullptr;
    }
    if (InputSubsystem.IsValid() && AddedContext.IsValid())
    {
        InputSubsystem->RemoveMappingContext(AddedContext.Get());
    }
    AddedContext.Reset();
    InputSubsystem.Reset();
    BoundController.Reset();
}

void UCTAbilityInputComponent::InputStarted(FGameplayTag Tag, float ChargeThreshold)
{
    if (auto* System=ResolveAbilitySystem(); System && System->HasMatchingGameplayTag(CTGameplayTags::Counter)) return;
    const FGameplayTag ChargedInput = ChargedInputFor(Tag);
    auto* ASC = ChargeThreshold > 0.f && ChargedInput.IsValid() ? ResolveAbilitySystem() : nullptr;
    auto* Table = ASC ? UCTGA_MeleeCombo::FindLoadedTable(GetOwner()) : nullptr;
    if (!Table)
    {
        RouteTag(Tag, true);
        return;
    }

    FGameplayTagContainer Tags;
    ASC->GetOwnedGameplayTags(Tags);
    auto* Combo = FindActiveCombo(*ASC);
    ECTComboInput Type = ECTComboInput::Restart;
    const bool bCanCharge = Combo ? Combo->CanReserveComboInput(ChargedInput, Type) :
        !FCTAttackRow::ResolveEntry(*Table, ChargedInput, Tags).IsNone();
    if (!bCanCharge)
    {
        RouteTag(Tag, true);
        return;
    }

    ClearAttackPress(true);
    const float Threshold = FMath::Min(ChargeThreshold, 1.f);
    auto& Press = PendingAttack.Emplace();
    Press.Input = Tag;
    Press.ChargedInput = ChargedInput;
    Press.Combo = Combo;
    Press.Table = Table;
    Press.Deadline = GetWorld()->GetTimeSeconds() + Threshold;
    Press.bContinuesActiveAbility = Combo != nullptr;
    Press.bAdvance = Type == ECTComboInput::Advance;
    if (Combo)
    {
        Press.Step = Combo->GetComboStepSerial();
        Combo->ReserveComboInput(ChargedInput, Type, Threshold + 0.05f);
    }
    PendingAttackASC = ASC;
    ActivationDelegate = ASC->AbilityActivatedCallbacks.AddUObject(this, &ThisClass::OnAbilityActivated);
    GetWorld()->GetTimerManager().SetTimer(ChargeTimer, this, &ThisClass::HoldThresholdReached, Threshold, false);
}

void UCTAbilityInputComponent::InputEnded(FGameplayTag Tag, bool bCanceled)
{
    if (PendingAttack.IsSet() && PendingAttack->Input == Tag)
    {
        if (bCanceled)
        {
            ClearAttackPress(true);
        }
        else
        {
            ResolveAttackPress(GetWorld()->GetTimeSeconds() >= PendingAttack->Deadline);
        }
    }
    FGameplayTag ChargedInput;
    if (ChargedPresses.RemoveAndCopyValue(Tag, ChargedInput))
    {
        if (auto* ASC = ResolveAbilitySystem())
        {
            if (bCanceled)
            {
                if (auto* Combo = FindActiveCombo(*ASC))
                {
                    Combo->CancelChargeInput(ChargedInput);
                }
            }
            ASC->SetInputTagHeld(ChargedInput, false);
        }
    }
    if (HeldTags.Contains(Tag))
    {
        RouteTag(Tag, false);
    }
}

void UCTAbilityInputComponent::HoldThresholdReached()
{
    ResolveAttackPress(true);
}

void UCTAbilityInputComponent::ResolveAttackPress(bool bCharge)
{
    if (!PendingAttack.IsSet())
    {
        return;
    }
    const FAttackPress Press = *PendingAttack;
    auto* ASC = PendingAttackASC.Get();
    ClearAttackPress(false);
    if (!ASC || ASC != ResolveAbilitySystem() || !Press.Table.IsValid() ||
        UCTGA_MeleeCombo::FindLoadedTable(GetOwner()) != Press.Table.Get())
    {
        return;
    }
    auto* Combo = FindActiveCombo(*ASC);
    if ((Press.bContinuesActiveAbility && (!Combo || Combo != Press.Combo.Get() || Combo->GetComboStepSerial() != Press.Step)) ||
        (!Press.bContinuesActiveAbility && Combo))
    {
        return;
    }
    const FGameplayTag InputTag = bCharge ? Press.ChargedInput : Press.Input;
    if (bCharge)
    {
        ChargedPresses.Add(Press.Input, InputTag);
        ASC->SetInputTagHeld(InputTag, true);
    }
    if (Combo)
    {
        Combo->SubmitReservedComboInput(Press.Step, InputTag,
            Press.bAdvance ? ECTComboInput::Advance : ECTComboInput::Restart);
        return;
    }
    ASC->AbilityInputTagPressed(InputTag);
    if (!bCharge)
    {
        ASC->AbilityInputTagReleased(InputTag);
    }
}

void UCTAbilityInputComponent::ClearAttackPress(bool bCancel)
{
    if (bCancel && PendingAttack.IsSet())
    {
        if (auto* Combo = PendingAttack->Combo.Get(); Combo && Combo->IsActive() &&
            PendingAttack->Step == Combo->GetComboStepSerial())
        {
            Combo->ReserveComboInput(PendingAttack->ChargedInput,
                PendingAttack->bAdvance ? ECTComboInput::Advance : ECTComboInput::Restart, 0.f);
        }
    }
    if (auto* ASC = PendingAttackASC.Get())
    {
        ASC->AbilityActivatedCallbacks.Remove(ActivationDelegate);
    }
    PendingAttack.Reset();
    PendingAttackASC.Reset();
    ActivationDelegate.Reset();
    GetWorld()->GetTimerManager().ClearTimer(ChargeTimer);
}

void UCTAbilityInputComponent::OnAbilityActivated(UGameplayAbility* Ability)
{
    using namespace CTGameplayTags;
    const auto& Tags = Ability->GetAssetTags();
    if (Tags.HasTag(AbilityDodge) || Tags.HasTag(AbilityBlock) || Tags.HasTag(AbilityEquip) ||
        Tags.HasTag(AbilityHitReact) || Tags.HasTag(AbilityDeath))
    {
        ClearAttackPress(true);
    }
}

UCTAbilitySystemComponent* UCTAbilityInputComponent::ResolveAbilitySystem() const
{
    const APawn* Pawn = Cast<APawn>(GetOwner());
    if (!Pawn)
    {
        return nullptr;
    }
    if (const UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(GetOwner()))
    {
        if (UCTAbilitySystemComponent* ASC = Cast<UCTAbilitySystemComponent>(Equipment->GetAbilitySystem()))
        {
            return ASC;
        }
    }
    if (auto* ASC = Cast<UCTAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn)))
    {
        return ASC;
    }
    return Cast<UCTAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn->GetPlayerState()));
}

void UCTAbilityInputComponent::RouteTag(FGameplayTag Tag, bool bPressed)
{
    if (bPressed)
    {
        ++HeldTags.FindOrAdd(Tag);
    }
    else if (int32* Count = HeldTags.Find(Tag))
    {
        if (--*Count > 0)
        {
            return;
        }
        HeldTags.Remove(Tag);
    }
    if (UCTAbilitySystemComponent* ASC = ResolveAbilitySystem())
    {
        if (bPressed)
        {
            ASC->AbilityInputTagPressed(Tag);
        }
        else
        {
            ASC->AbilityInputTagReleased(Tag);
        }
    }
}
