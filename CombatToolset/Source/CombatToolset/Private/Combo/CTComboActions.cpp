#include "Combo/CTComboActions.h"
#include "AI/CTCombatAI.h"
#include "Hitbox/CTAnimNotifies_Hitbox.h"
#include "HAL/IConsoleManager.h"
#include "Animation/CTCombatAnimSet.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combo/CTAnimNotifyState_ComboWindow.h"
#include "Abilities/CTCombatAttributes.h"
#include "Combo/CTGA_MeleeCombo.h"
#include "CTGameplayTags.h"
#include "Equipment/CTEquipmentComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/RootMotionSource.h"
#include "Hitbox/CTHitboxComponent.h"

namespace
{
TAutoConsoleVariable<int32> CVarCTTiming(TEXT("ct.Combo.Timing"), 0, TEXT("Log combo playback phases and rates."));

FGameplayTag RequestTag(ECTComboInput Type)
{
    return Type == ECTComboInput::Advance ? CTGameplayTags::ComboAdvance : CTGameplayTags::ComboRestart;
}

int32 WindowIndex(ECTComboWindow Window)
{
    return static_cast<int32>(Window);
}
}

bool CTCombo::IsTimingDebugEnabled()
{
    return CVarCTTiming.GetValueOnGameThread() != 0;
}

TArray<FGAEEventInterest> UCTTrigger_ComboInput::GetInterests_Implementation() const
{
    return {{EGAEEventSource::Manual, RequestTag(Type)}};
}

bool UCTTrigger_ComboInput::Matches_Implementation(const FGAEExecutionContext& Context) const
{
    return Context.Event.Source == EGAEEventSource::Manual && Context.Event.Tag == RequestTag(Type) &&
        Context.Event.bHasGameplayEvent && Context.Event.GameplayEvent.EventTag == Input;
}

bool UCTCondition_ComboEdge::Evaluate_Implementation(const FGAEExecutionContext& Context) const
{
    auto* Combo = Cast<UCTGA_MeleeCombo>(Context.Ability);
    return Combo && Combo->StageTransition(Input, Type);
}

void FCTComboPlayback::Configure(const UAnimMontage& Clip, float Start, float Limit, float WindupScale, float RecoveryScale)
{
    float First = Limit, Last = Start, MarkerStart = Limit, MarkerEnd = Limit;
    for (const FAnimNotifyEvent& Event : Clip.Notifies)
    {
        const float At = Event.GetTime();
        if (!Event.NotifyStateClass || At >= Limit || At + Event.GetDuration() <= Start) continue;
        if (Event.NotifyStateClass->IsA<UCTAnimNotifyState_HitWindow>())
        {
            First = FMath::Min(First, FMath::Max(Start, At));
            Last = FMath::Max(Last, At + Event.GetDuration());
        }
        else if (Event.NotifyStateClass->IsA<UCTAnimNotifyState_AttackWindup>() && At < MarkerStart)
        {
            MarkerStart = At;
            MarkerEnd = At + Event.GetDuration();
        }
    }
    if (First >= Limit) return;
    Begin = MarkerStart < First ? FMath::Max(Start, MarkerStart) : Start;
    End = FMath::Min(First, MarkerEnd);
    RecoverAt = Last;
    const auto SafeScale = [](float Value) { return FMath::IsFinite(Value) ? FMath::Clamp(Value, .1f, 3.f) : 1.f; };
    Windup = Base * SafeScale(WindupScale);
    Recovery = Base * SafeScale(RecoveryScale);
}

float FCTComboPlayback::RateAt(float Position) const
{
    if (Position >= RecoverAt) return Recovery;
    return Position >= Begin && Position < End ? Windup : Base;
}

float FCTComboPlayback::Advance(float Position, float Seconds) const
{
    for (float Boundary : {Begin, End, RecoverAt})
    {
        if (Boundary <= Position || Boundary == MAX_flt) continue;
        const float Duration = (Boundary - Position) / RateAt(Position);
        if (Seconds < Duration) break;
        Position = Boundary;
        Seconds -= Duration;
    }
    return Position + Seconds * RateAt(Position);
}

UCTAction_ComboStep::UCTAction_ComboStep()
{
    bTick = true;
    Events.Add({EGAEEventSource::InputPressed, CTGameplayTags::InputMove});
    for (int32 Index = 0; Index < WindowIndex(ECTComboWindow::Count); ++Index)
    {
        for (bool bBegin : {true, false})
        {
            Events.Add({EGAEEventSource::GameplayEvent, CTComboWindowEvent(static_cast<ECTComboWindow>(Index), bBegin)});
        }
    }
}

void UCTAction_ComboStep::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    auto& Combo = *CastChecked<UCTGA_MeleeCombo>(Context.Ability);
    Combo.OpenWindows.SetNumZeroed(WindowIndex(ECTComboWindow::Count));
    const FCTAttackRow* Row = Combo.EnterAttack(Context) ? Combo.GetAttackRow() : nullptr;
    Montage = Row ? UCTCombatAnimSet::ForActor<UAnimMontage>(Context.Avatar, Row->AnimationTag) : nullptr;
    if (!Montage)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    bCharging = Row->IsCharged();
    if (bCharging && (!Montage->IsValidSectionName(Row->ChargeHoldSection) ||
        !Montage->IsValidSectionName(Row->ChargeReleaseSection)))
    {
        FinishAction(EGAEResult::Failed);
        return;
    }

    if (const auto* Armor = Row->ArmorEffect.GetDefaultObject();
        Armor && Context.ASC->IsOwnerActorAuthoritative() && Armor->DurationPolicy != EGameplayEffectDurationType::Instant)
    {
        ApplyEffectScoped(Row->ArmorEffect);
    }
    StartSection = Row->StartSection;
    const auto SpeedAttribute = UCTCombatAttributes::GetAttackSpeedAttribute();
    const float AttackSpeed = Context.ASC->HasAttributeSetForAttribute(SpeedAttribute)
        ? Context.ASC->GetNumericAttribute(SpeedAttribute) : 1.f;
    const float EffectiveRate = Row->PlayRate * (FMath::IsFinite(AttackSpeed) && AttackSpeed > 0.f ? AttackSpeed : 1.f);
    Playback = {};
    Playback.Base = Playback.Windup = Playback.Recovery = EffectiveRate;
    float Start = 0.f;
    float End = Montage->GetPlayLength();
    const int32 Section = Montage->GetSectionIndex(StartSection);
    if (Section != INDEX_NONE) Montage->GetSectionStartAndEndTime(Section, Start, End);
    const auto* Pawn = Cast<APawn>(Context.Avatar);
    if (!bCharging && Pawn && Pawn->HasAuthority() && Pawn->GetController() && !Pawn->IsPlayerControlled())
    {
        const auto* AI = Pawn->FindComponentByClass<UCTCombatAIComponent>();
        if (AI && AI->Profile)
        {
            const auto* Override = AI->Profile->AttackTimingOverrides.Find(Combo.GetCurrentComboRow());
            const auto& Timing = Override ? *Override : AI->Profile->AttackTiming;
            const auto* Edge = Combo.FindComboEdge(Combo.GetStateMachineInstance().LastTransition);
            const bool bChain = Edge && Edge->Type == ECTComboInput::Advance;
            Playback.Configure(*Montage, Start, End, bChain ? Timing.ChainWindupRate : Timing.WindupRate, Timing.RecoveryRate);
        }
    }
    StartTimeSeconds = 0.f;
    bHasExplicitRecovery = Montage->Notifies.ContainsByPredicate([](const FAnimNotifyEvent& Event)
    {
        const auto* Notify = Cast<UCTAnimNotifyState_ComboWindow>(Event.NotifyStateClass);
        return Notify && Notify->WindowType == ECTComboWindow::Recovery;
    });
    PartTag = CTGameplayTags::PartMainHand;
    if (const auto* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
        Equipment && Equipment->GetEquipState() == ECTEquipState::Equipped)
    {
        FCTWeaponRow Weapon;
        if (Equipment->GetActiveWeaponRow(Weapon))
        {
            const auto* Part = Weapon.Meshes.FindByPredicate([](const FCTEquipmentMeshPart& Mesh)
            {
                return Mesh.PartTag.IsValid() && Mesh.PartTag != CTGameplayTags::PartScabbard;
            });
            if (Part)
            {
                PartTag = Part->PartTag;
            }
        }
    }

    if (!bCharging && Combo.RestoreAt > 0 && FMath::IsFinite(EffectiveRate) && EffectiveRate > 0)
    {
        StartTimeSeconds = FMath::Clamp(Playback.Advance(Start, static_cast<float>(GetWorld()->GetTimeSeconds() - Combo.RestoreAt)),
            Start, FMath::Max(Start, End - 0.04f));
        StartSection = NAME_None;
        if (!bHasExplicitRecovery)
        {
            bImplicitRecovery = Montage->Notifies.ContainsByPredicate([this](const FAnimNotifyEvent& Event)
            {
                const auto* Notify = Cast<UCTAnimNotifyState_ComboWindow>(Event.NotifyStateClass);
                return Notify && Notify->WindowType == ECTComboWindow::Combo && Event.GetEndTriggerTime() <= StartTimeSeconds;
            });
        }
    }
    AppliedRate = Playback.RateAt(FMath::Max(Start, StartTimeSeconds));
    PlayRate.Constant = AppliedRate;
    if (CVarCTTiming.GetValueOnGameThread())
        UE_LOG(LogTemp, Display, TEXT("CTTiming %s %s windup [%.3f,%.3f) recovery %.3f rates %.2f/%.2f/%.2f"),
            *GetNameSafe(Pawn), *Combo.GetCurrentComboRow().ToString(), Playback.Begin, Playback.End,
            Playback.RecoverAt == MAX_flt ? -1.f : Playback.RecoverAt, Playback.Windup, Playback.Base, Playback.Recovery);
    Combo.RestoreAt = 0;
    SetCancelable(bCharging || bImplicitRecovery);
    UGAEAction_PlayMontage::OnEnter_Implementation(Context);
    const FGameplayAbilityActorInfo* Info = Context.GetActorInfo();
    UAnimInstance* Anim = Info ? Info->GetAnimInstance() : nullptr;
    if (const FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
        Instance && Context.ASC->GetAnimatingAbility() == Context.Ability)
    {
        PlaybackId = Instance->GetInstanceID();
        Combo.ActiveStep = this;
        if (bCharging)
        {
            BlockChargeLocomotion(Context);
        }
        if (UGameplayMessageSubsystem::HasInstance(this))
        {
            FCTComboStepMessage Message;
            Message.Attacker = Context.Avatar;
            Message.Row = Combo.GetCurrentComboRow();
            UGameplayMessageSubsystem::Get(this).BroadcastMessage(CTGameplayTags::ComboStep, Message);
        }
    }
}

void UCTAction_ComboStep::BlockChargeLocomotion(const FGAEExecutionContext& Context)
{
    const auto* Info = Context.GetActorInfo();
    if (auto* Movement = Info ? Cast<UCharacterMovementComponent>(Info->MovementComponent.Get()) : nullptr)
    {
        // Animation root motion takes precedence. Keep directional input available for dodge.
        auto Source = MakeShared<FRootMotionSource_ConstantForce>();
        Source->InstanceName = TEXT("CTChargeLocomotion");
        Source->AccumulateMode = ERootMotionAccumulateMode::Override;
        Source->Priority = 5;
        Source->Force = FVector::ZeroVector;
        Source->Duration = -1.f;
        Source->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
        ChargeMovementSource = Movement->ApplyRootMotionSource(Source);
        ChargeMovement = Movement;
    }
}

void UCTAction_ComboStep::RestoreChargeLocomotion()
{
    if (auto* Movement = ChargeMovement.Get(); Movement &&
        ChargeMovementSource != static_cast<uint16>(ERootMotionSourceID::Invalid))
    {
        Movement->RemoveRootMotionSourceByID(ChargeMovementSource);
    }
    ChargeMovement.Reset();
    ChargeMovementSource = static_cast<uint16>(ERootMotionSourceID::Invalid);
}

bool UCTAction_ComboStep::CanReserveAdvance(const UCTGA_MeleeCombo& Ability) const
{
    return !bCharging && (IsOpen(Ability, ECTComboWindow::InputBuffer) || IsOpen(Ability, ECTComboWindow::Combo));
}

bool UCTAction_ComboStep::CanReserveRestart(const UCTGA_MeleeCombo& Ability) const
{
    return !bCharging && IsRecovery(Ability);
}

void UCTAction_ComboStep::SubmitReservedInput(UCTGA_MeleeCombo& Ability, FGameplayTag Input, ECTComboInput Type)
{
    if (Type == ECTComboInput::Advance && !bReachedComboWindow)
    {
        Ability.BufferedInput = Input;
        Ability.InputReservedUntil = 0;
        return;
    }
    RequestCombo(Ability, Input, Type);
}

void UCTAction_ComboStep::OnMontageCompleted()
{
    const auto* Combo = CastChecked<UCTGA_MeleeCombo>(GetAbility());
    if (Combo->InputReservedUntil > GetWorld()->GetTimeSeconds())
    {
        bMontageCompleted = true;
        return;
    }
    UGAEAction_PlayMontage::OnMontageCompleted();
}

bool UCTAction_ComboStep::IsOpen(const UCTGA_MeleeCombo& Ability, ECTComboWindow Window) const
{
    const int32 Index = WindowIndex(Window);
    return Ability.OpenWindows.IsValidIndex(Index) && Ability.OpenWindows[Index] > 0;
}

bool UCTAction_ComboStep::IsRecovery(const UCTGA_MeleeCombo& Ability) const
{
    return bImplicitRecovery || IsOpen(Ability, ECTComboWindow::Recovery);
}

void UCTAction_ComboStep::SetCancelable(bool bNewCancelable)
{
    if (bCancelable == bNewCancelable)
    {
        return;
    }
    bCancelable = bNewCancelable;
    if (bCancelable)
    {
        RemoveTagScoped(CTGameplayTags::AttackUncancelable);
    }
    else
    {
        AddTagsScoped(FGameplayTagContainer(CTGameplayTags::AttackUncancelable));
    }
}

bool UCTAction_ComboStep::RequestCombo(UCTGA_MeleeCombo& Ability, FGameplayTag Input, ECTComboInput Type)
{
    if (Ability.ResolveComboInput(Input, Type).IsNone())
    {
        return false;
    }
    FGAEEvent Event;
    Event.Source = EGAEEventSource::Manual;
    Event.Tag = RequestTag(Type);
    Event.bHasGameplayEvent = true;
    Event.GameplayEvent.EventTag = Input;
    PostEvent(Event);
    return true;
}

void UCTAction_ComboStep::OnEvent_Implementation(const FGAEExecutionContext& Context)
{
    if (PlaybackId == INDEX_NONE)
    {
        return;
    }
    auto& Combo = *CastChecked<UCTGA_MeleeCombo>(Context.Ability);
    const auto& Event = Context.Event;
    const FGameplayAbilityActorInfo* Info = Context.GetActorInfo();
    const bool bProcessInput = Info && Info->IsLocallyControlled();
    if ((Event.Source == EGAEEventSource::InputPressed || Event.Source == EGAEEventSource::GameplayEvent) &&
        Combo.IsAttackInput(Event.Tag))
    {
        if (!bProcessInput || bCharging)
        {
            return;
        }
        if (IsOpen(Combo, ECTComboWindow::Combo))
        {
            RequestCombo(Combo, Event.Tag, ECTComboInput::Advance);
        }
        else if (IsRecovery(Combo))
        {
            RequestCombo(Combo, Event.Tag, ECTComboInput::Restart);
        }
        else if (IsOpen(Combo, ECTComboWindow::InputBuffer))
        {
            Combo.BufferedInput = Event.Tag;
        }
        return;
    }
    if (Event.Source == EGAEEventSource::InputPressed && Event.Tag == CTGameplayTags::InputMove)
    {
        OnTick_Implementation(Context, 0.f);
        return;
    }
    if (!Event.bHasGameplayEvent || Event.GameplayEvent.OptionalObject != Montage ||
        Event.GameplayEvent.EventMagnitude != static_cast<float>(PlaybackId))
    {
        return;
    }
    for (int32 Index = 0; Index < WindowIndex(ECTComboWindow::Count); ++Index)
    {
        const auto Window = static_cast<ECTComboWindow>(Index);
        const bool bBegin = Event.Tag == CTComboWindowEvent(Window, true);
        if (bBegin || Event.Tag == CTComboWindowEvent(Window, false))
        {
            UpdateWindow(Context, Combo, Window, bBegin);
            return;
        }
    }
}

void UCTAction_ComboStep::UpdateWindow(const FGAEExecutionContext& Context, UCTGA_MeleeCombo& Combo,
    ECTComboWindow Window, bool bBegin)
{
    int32& Count = Combo.OpenWindows[WindowIndex(Window)];
    const bool bWasOpen = Count > 0;
    Count = FMath::Max(0, Count + (bBegin ? 1 : -1));
    if (bWasOpen == (Count > 0))
    {
        return;
    }
    if (Window == ECTComboWindow::Combo && !bHasExplicitRecovery)
    {
        bImplicitRecovery = !bBegin;
    }
    SetCancelable(bCharging || IsOpen(Combo, ECTComboWindow::Cancel) ||
        IsOpen(Combo, ECTComboWindow::Combo) || IsRecovery(Combo));
    if (Window == ECTComboWindow::HitDetection)
    {
        SendHitbox(Context, bBegin);
    }
    if (Window == ECTComboWindow::Combo && bBegin)
    {
        bReachedComboWindow = true;
        const FGameplayTag Input = Combo.BufferedInput;
        Combo.BufferedInput = {};
        if (Input.IsValid())
        {
            RequestCombo(Combo, Input, ECTComboInput::Advance);
        }
    }
}

void UCTAction_ComboStep::OnTick_Implementation(const FGAEExecutionContext& Context, float)
{
    auto* Combo = CastChecked<UCTGA_MeleeCombo>(Context.Ability);
    const auto* ASC = Cast<UCTAbilitySystemComponent>(Context.ASC);
    const auto* Info = Context.GetActorInfo();
    const bool bReserved = Combo->InputReservedUntil > GetWorld()->GetTimeSeconds();
    if (bMontageCompleted && !bReserved)
    {
        UGAEAction_PlayMontage::OnMontageCompleted();
        return;
    }
    if (Playback.RecoverAt != MAX_flt && Info && Context.ASC->GetAnimatingAbility() == Combo)
    {
        auto* Anim = Info->GetAnimInstance();
        const auto* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
        // Hit stop owns a zero rate and restores the previous phase when it ends.
        if (Instance && Instance->GetInstanceID() == PlaybackId && Instance->GetPlayRate() > 0.f)
        {
            const float Desired = Playback.RateAt(Instance->GetPosition());
            if (!FMath::IsNearlyEqual(Desired, AppliedRate))
            {
                AppliedRate = Desired;
                Context.ASC->CurrentMontageSetPlayRate(Desired);
                if (CVarCTTiming.GetValueOnGameThread())
                    UE_LOG(LogTemp, Display, TEXT("CTTiming %s position %.3f rate %.2f"),
                        *GetNameSafe(Montage), Instance->GetPosition(), Desired);
            }
        }
    }
    if (bCharging && Info && ASC)
    {
        const auto* Row = Combo->GetAttackRow();
        auto* Anim = Info->GetAnimInstance();
        const auto* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
        if (!Row || !Instance || Instance->GetInstanceID() != PlaybackId)
        {
            return;
        }
        if (Info->IsLocallyControlled() && !Combo->bChargeReleased && !ASC->IsInputTagHeld(Row->ChargeInput))
        {
            Combo->FinishCharging(false);
        }
        if (Combo->bChargeReleased && !bReleaseLinked)
        {
            Anim->Montage_SetNextSection(Row->ChargeHoldSection, Row->ChargeReleaseSection, Montage);
            bReleaseLinked = true;
        }
        const int32 ReleaseSection = Montage->GetSectionIndex(Row->ChargeReleaseSection);
        if (Montage->GetSectionIndexFromPosition(Instance->GetPosition()) == ReleaseSection)
        {
            bCharging = false;
            RestoreChargeLocomotion();
            SetCancelable(IsOpen(*Combo, ECTComboWindow::Cancel) || IsOpen(*Combo, ECTComboWindow::Combo) ||
                IsRecovery(*Combo));
        }
        return;
    }
    if (PlaybackId != INDEX_NONE && !bReserved && ASC && Info && Info->IsLocallyControlled() && IsRecovery(*Combo) &&
        ASC->IsInputTagHeld(CTGameplayTags::InputMove))
    {
        FGAEEvent Event;
        Event.Source = EGAEEventSource::GameplayEvent;
        Event.Tag = CTGameplayTags::ComboMoveExit;
        PostEvent(Event);
    }
}

void UCTAction_ComboStep::SendHitbox(const FGAEExecutionContext& Context, bool bBegin) const
{
    if (Context.ASC)
    {
        FGameplayEventData Data;
        Data.EventTag = bBegin ? CTGameplayTags::HitboxBegin : CTGameplayTags::HitboxEnd;
        Data.Instigator = Context.Avatar;
        Data.Target = Context.Avatar;
        Data.TargetTags.AddTag(PartTag);
        Context.ASC->HandleGameplayEvent(Data.EventTag, &Data);
    }
}

void UCTAction_ComboStep::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    RestoreChargeLocomotion();
    auto& Combo = *CastChecked<UCTGA_MeleeCombo>(Context.Ability);
    if (auto* Hitbox = Context.Avatar ? Context.Avatar->FindComponentByClass<UCTHitboxComponent>() : nullptr)
    {
        Hitbox->EndWindowsFromSource(&Combo);
    }
    PlaybackId = INDEX_NONE;
    if (IsOpen(Combo, ECTComboWindow::HitDetection))
    {
        SendHitbox(Context, false);
    }
    Combo.OpenWindows.Reset();
    Combo.BufferedInput = {};
    Combo.ActiveStep.Reset();
    UGAEAction_PlayMontage::OnExit_Implementation(Context, Reason);
    Montage = nullptr;
    bCancelable = true;
    bImplicitRecovery = false;
    bReachedComboWindow = false;
    bMontageCompleted = false;
    bCharging = false;
    bReleaseLinked = false;
}
