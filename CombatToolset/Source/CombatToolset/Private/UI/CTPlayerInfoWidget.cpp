#include "UI/CTPlayerInfoWidget.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/CTCombatAttributes.h"
#include "AbilitySystemGlobals.h"
#include "Components/ProgressBar.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace
{
    float GetPercent(const UAbilitySystemComponent* ASC, const FGameplayAttribute& Current, const FGameplayAttribute& Max)
    {
        const float Cap = ASC ? ASC->GetNumericAttribute(Max) : 0.f;
        return Cap > 0.f ? FMath::Clamp(ASC->GetNumericAttribute(Current) / Cap, 0.f, 1.f) : 0.f;
    }
}

void UCTPlayerInfoWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (APlayerController* PC = GetOwningPlayer())
    {
        ObservedController = PC;
        PC->OnPossessedPawnChanged.AddUniqueDynamic(this, &ThisClass::HandlePawnChanged);
        if (UGameInstance* GameInstance = PC->GetGameInstance())
        {
            // ClientRestart can receive the pawn before the controller's Pawn RepNotify.
            ObservedGameInstance = GameInstance;
            GameInstance->GetOnPawnControllerChanged().AddUniqueDynamic(this, &ThisClass::HandlePawnControllerChanged);
        }
    }
    TryBindAttributes();
}

void UCTPlayerInfoWidget::NativeDestruct()
{
    if (APlayerController* PC = ObservedController.Get())
    {
        PC->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::HandlePawnChanged);
    }
    if (UGameInstance* GameInstance = ObservedGameInstance.Get())
    {
        GameInstance->GetOnPawnControllerChanged().RemoveDynamic(this, &ThisClass::HandlePawnControllerChanged);
    }
    ObservedController.Reset();
    ObservedGameInstance.Reset();
    UnbindAttributes();
    Super::NativeDestruct();
}

void UCTPlayerInfoWidget::HandlePawnChanged(APawn*, APawn*)
{
    TryBindAttributes();
}

void UCTPlayerInfoWidget::HandlePawnControllerChanged(APawn* Pawn, AController* Controller)
{
    if (const APlayerController* PC = ObservedController.Get(); PC && PC == Controller && PC->GetPawn() == Pawn)
    {
        TryBindAttributes();
    }
}

void UCTPlayerInfoWidget::TryBindAttributes()
{
    const APlayerController* PC = ObservedController.Get();
    UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC ? PC->GetPawn() : nullptr);
    if (ASC && ASC == BoundASC.Get())
    {
        return;
    }

    UnbindAttributes();
    if (ASC && ASC->GetSet<UCTCombatAttributes>())
    {
        BoundASC = ASC;
        const FGameplayAttribute Attributes[] = {
            UCTCombatAttributes::GetHealthAttribute(), UCTCombatAttributes::GetMaxHealthAttribute(),
            UCTCombatAttributes::GetPostureAttribute(), UCTCombatAttributes::GetMaxPostureAttribute()
        };
        for (const FGameplayAttribute& Attribute : Attributes)
        {
            AttributeHandles.Add(Attribute, ASC->GetGameplayAttributeValueChangeDelegate(Attribute)
                .AddUObject(this, &ThisClass::HandleAttributeChanged));
        }
    }
    else if (ASC)
    {
        PendingASC = ASC;
        if (auto* CombatASC = Cast<UCTAbilitySystemComponent>(ASC))
        {
            StartupDataHandle = CombatASC->OnStartupDataApplied.AddUObject(this, &ThisClass::CheckAttributeSetReady);
        }
        // The Pawn can arrive before its startup-granted AttributeSet. Its default values
        // may not send RepNotifies, so retry binding, not reading the values every frame.
        if (UWorld* World = GetWorld())
        {
            World->GetTimerManager().SetTimer(AttributeReadyTimer, this, &ThisClass::CheckAttributeSetReady, 0.1f, true);
        }
    }
    RefreshBars();
}

void UCTPlayerInfoWidget::CheckAttributeSetReady()
{
    const auto* ASC = PendingASC.Get();
    if (!ASC || ASC->GetSet<UCTCombatAttributes>())
    {
        TryBindAttributes();
    }
}

void UCTPlayerInfoWidget::UnbindAttributes()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(AttributeReadyTimer);
    }
    if (auto* CombatASC = Cast<UCTAbilitySystemComponent>(PendingASC.Get()); CombatASC && StartupDataHandle.IsValid())
    {
        CombatASC->OnStartupDataApplied.Remove(StartupDataHandle);
    }
    StartupDataHandle.Reset();
    PendingASC.Reset();
    if (UAbilitySystemComponent* ASC = BoundASC.Get())
    {
        for (const auto& Pair : AttributeHandles)
        {
            ASC->GetGameplayAttributeValueChangeDelegate(Pair.Key).Remove(Pair.Value);
        }
    }
    AttributeHandles.Reset();
    BoundASC.Reset();
}

void UCTPlayerInfoWidget::HandleAttributeChanged(const FOnAttributeChangeData&)
{
    RefreshBars();
}

void UCTPlayerInfoWidget::RefreshBars()
{
    const UAbilitySystemComponent* ASC = BoundASC.Get();
    const float HealthPercent = GetPercent(ASC, UCTCombatAttributes::GetHealthAttribute(), UCTCombatAttributes::GetMaxHealthAttribute());
    const float PosturePercent = GetPercent(ASC, UCTCombatAttributes::GetPostureAttribute(), UCTCombatAttributes::GetMaxPostureAttribute());
    if (HealthBar)
    {
        HealthBar->SetPercent(HealthPercent);
    }
    if (PostureBar)
    {
        PostureBar->SetPercent(PosturePercent);
    }
    OnAttributeRefreshed(HealthPercent, PosturePercent);
}
