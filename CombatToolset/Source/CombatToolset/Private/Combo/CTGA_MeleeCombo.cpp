#include "Combo/CTGA_MeleeCombo.h"
#include "Animation/CTCombatAnimSet.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Combo/CTComboActions.h"
#include "CTGameplayTags.h"
#include "Defense/CTDefenseLibrary.h"
#include "Equipment/CTEquipmentComponent.h"
#include "Hitbox/CTHitboxComponent.h"

UCTGA_MeleeCombo::UCTGA_MeleeCombo()
{
    using namespace CTGameplayTags;
    bServerRespectsRemoteAbilityCancellation = false;
    SetAssetTags(FGameplayTagContainer(AbilityMelee));
    ActivationOwnedTags.AddTag(StateAttacking);
    ActivationBlockedTags.AddTag(DodgeLocked);
    ActivationBlockedTags.AddTag(HitReactLocked);
    ActivationBlockedTags.AddTag(Dead);
    CancelAbilitiesWithTag.AddTag(AbilityDodge);
    CancelAbilitiesWithTag.AddTag(AbilityBlock);
    ActivationBlockedTags.AddTag(Counter);
    for (FGameplayTag Tag : {InputLight.GetTag(), InputHeavy.GetTag(), InputChargedLight.GetTag(), InputChargedHeavy.GetTag()})
    {
        FAbilityTriggerData& Trigger = AbilityTriggers.AddDefaulted_GetRef();
        Trigger.TriggerTag = Tag;
        Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
    }
}

bool UCTGA_MeleeCombo::IsAttackInput(FGameplayTag Tag) const
{
    return HasGameplayEventTrigger(Tag);
}

bool UCTGA_MeleeCombo::AcceptsInputTag(FGameplayTag InputTag) const
{
    return InputTag == CTGameplayTags::InputMove || IsAttackInput(InputTag);
}

UDataTable* UCTGA_MeleeCombo::FindLoadedTable(AActor* Avatar)
{
    const auto* Equipment = UCTEquipmentComponent::FindEquipment(Avatar);
    if (!Equipment)
    {
        return nullptr;
    }
    const ECTEquipState State = Equipment->GetEquipState();
    if (State == ECTEquipState::Equipping || State == ECTEquipState::Unequipping)
    {
        return nullptr;
    }
    const FName Weapon = State == ECTEquipState::Equipped ? Equipment->GetWeaponInSlot(Equipment->GetActiveSlot()) : Equipment->UnarmedRow;
    const FCTWeaponRow* Row = Equipment->FindRow(Weapon);
    if (Row)
    {
        for (const FInstancedStruct& Fragment : Row->Fragments)
        {
            const FCTComboFragment* Combo = Fragment.GetPtr<FCTComboFragment>();
            UDataTable* Table = Combo ? Combo->ComboTable.Get() : nullptr;
            if (Table && Table->GetRowStruct() == FCTAttackRow::StaticStruct())
            {
                return Table;
            }
        }
    }
    return nullptr;
}

bool UCTGA_MeleeCombo::CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
    FGameplayTagContainer* RelevantTags) const
{
    return !IsActive() && FindLoadedTable(Info ? Info->AvatarActor.Get() : nullptr) && Super::CanActivateAbility(Handle, Info, SourceTags, TargetTags, RelevantTags);
}

bool UCTGA_MeleeCombo::ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* Info,
    const FGameplayEventData* Payload) const
{
    if (!Payload || !IsAttackInput(Payload->EventTag) || !Info || !Info->AbilitySystemComponent.IsValid())
    {
        return false;
    }
    FGameplayTagContainer Tags;
    Info->AbilitySystemComponent->GetOwnedGameplayTags(Tags);
    const UDataTable* Table = FindLoadedTable(Info ? Info->AvatarActor.Get() : nullptr);
    const FCTAttackRow* Row = Table ? Table->FindRow<FCTAttackRow>(FCTAttackRow::ResolveEntry(*Table, Payload->EventTag, Tags),
        TEXT("Melee combo entry"), false) : nullptr;
    return Row && UCTCombatAnimSet::ForActor<UAnimMontage>(Info->AvatarActor.Get(), Row->AnimationTag) && Super::ShouldAbilityRespondToEvent(Info, Payload);
}

void UCTGA_MeleeCombo::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData)
{
    ComboTable = FindLoadedTable(Info ? Info->AvatarActor.Get() : nullptr);
    if (!ComboTable || !TriggerData || !IsAttackInput(TriggerData->EventTag))
    {
        EndAbility(Handle, Info, ActivationInfo, true, true);
        return;
    }
    Super::ActivateAbility(Handle, Info, ActivationInfo, TriggerData);
}

void UCTGA_MeleeCombo::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
    const bool bEnding = IsEndAbilityValid(Handle, Info) && ScopeLockCount == 0;
    Super::EndAbility(Handle, Info, ActivationInfo, bReplicateEndAbility, bWasCancelled);
    if (bEnding && !IsActive())
    {
        if (AActor* Avatar = Info ? Info->AvatarActor.Get() : nullptr)
        {
            if (auto* Hitbox = Avatar->FindComponentByClass<UCTHitboxComponent>())
            {
                Hitbox->EndWindowsFromSource(this);
            }
        }
        ComboTable = nullptr;
        CurrentRow = ConfirmedRow = StagedRow = NAME_None;
        TransitionTags.Reset();
        ConfirmedAt = RestoreAt = 0;
        bRestoreRow = bResolvingAfterCorrection = false;
        RowHistory.Reset();
        BufferedInput = {};
        InputReservedUntil = 0;
        bChargeReleased = false;
        ActiveStep.Reset();
        OpenWindows.Reset();
        if (!bWasCancelled)
        {
            CTDefenseLibrary::TryResumeGuard(Info ? Info->AvatarActor.Get() : nullptr);
        }
    }
}

const UCTCondition_ComboEdge* UCTGA_MeleeCombo::FindComboEdge(int32 TransitionIndex) const
{
    const UGAEStateMachineDefinition* Definition = GetStateMachineDefinition();
    if (Definition && Definition->Transitions.IsValidIndex(TransitionIndex))
    {
        for (const FGAEConditionRow& Row : Definition->Transitions[TransitionIndex].Conditions.Rows)
        {
            if (const auto* Edge = Cast<UCTCondition_ComboEdge>(Row.Condition))
            {
                return Edge;
            }
        }
    }
    return nullptr;
}

FGameplayTagContainer UCTGA_MeleeCombo::GetComboTags() const
{
    FGameplayTagContainer Tags;
    if (const auto* ASC = GetAbilitySystemComponentFromActorInfo())
    {
        ASC->GetOwnedGameplayTags(Tags);
    }
    return Tags;
}

FName UCTGA_MeleeCombo::ResolveFrom(FName From, const FComboTransition& Transition, const FGameplayTagContainer& Tags) const
{
    if (!ComboTable)
    {
        return NAME_None;
    }
    const FName Next = Transition.Type == ECTComboInput::Restart
        ? FCTAttackRow::ResolveEntry(*ComboTable, Transition.Input, Tags)
        : FCTAttackRow::ResolveNext(*ComboTable, From, Transition.Input, Tags);
    const FCTAttackRow* Row = ComboTable->FindRow<FCTAttackRow>(Next, TEXT("Combo transition"), false);
    return Row && UCTCombatAnimSet::ForActor<UAnimMontage>(GetAvatarActorFromActorInfo(), Row->AnimationTag) ? Next : NAME_None;
}

FName UCTGA_MeleeCombo::ResolveComboInput(FGameplayTag Input, ECTComboInput Type) const
{
    return ResolveFrom(CurrentRow, {Input, Type}, GetComboTags());
}

bool UCTGA_MeleeCombo::StageTransition(FGameplayTag Input, ECTComboInput Type)
{
    TransitionTags = GetComboTags();
    StagedRow = ResolveFrom(CurrentRow, {Input, Type}, TransitionTags);
    return !StagedRow.IsNone();
}

const FCTAttackRow* UCTGA_MeleeCombo::GetAttackRow() const
{
    return ComboTable ? ComboTable->FindRow<FCTAttackRow>(CurrentRow, TEXT("Current combo row"), false) : nullptr;
}

bool UCTGA_MeleeCombo::CanReserveComboInput(FGameplayTag ChargedInput, ECTComboInput& Type) const
{
    const auto* Step = ActiveStep.Get();
    if (!IsActive() || !Step)
    {
        return false;
    }
    if (Step->CanReserveAdvance(*this) && !ResolveComboInput(ChargedInput, ECTComboInput::Advance).IsNone())
    {
        Type = ECTComboInput::Advance;
        return true;
    }
    Type = ECTComboInput::Restart;
    return Step->CanReserveRestart(*this) && !ResolveComboInput(ChargedInput, Type).IsNone();
}

void UCTGA_MeleeCombo::ReserveComboInput(FGameplayTag ChargedInput, ECTComboInput Type, float Seconds)
{
    InputReservedUntil = Seconds > 0.f ? GetWorld()->GetTimeSeconds() + Seconds : 0;
    if (!GetCurrentActorInfo()->IsNetAuthority())
    {
        ServerReserveComboInput(GetCurrentActivationInfo().GetActivationPredictionKey(),
            ActiveStepKey, CurrentRow, ChargedInput, Type, Seconds);
    }
}

void UCTGA_MeleeCombo::ServerReserveComboInput_Implementation(FPredictionKey ActivationKey,
    FPredictionKey StepKey, FName Row, FGameplayTag ChargedInput, ECTComboInput Type, float Seconds)
{
    if (IsActive() && ActiveStep.IsValid() && !ActiveStep->IsCharging() && CurrentRow == Row && ActiveStepKey == StepKey &&
        ActivationKey == GetCurrentActivationInfo().GetActivationPredictionKey() && FMath::IsFinite(Seconds) &&
        (ChargedInput == CTGameplayTags::InputChargedLight || ChargedInput == CTGameplayTags::InputChargedHeavy) &&
        (Type == ECTComboInput::Advance || Type == ECTComboInput::Restart) &&
        !ResolveComboInput(ChargedInput, Type).IsNone())
    {
        InputReservedUntil = Seconds > 0.f ? GetWorld()->GetTimeSeconds() + FMath::Min(Seconds, 1.f) + 0.2 : 0;
    }
}

void UCTGA_MeleeCombo::SubmitReservedComboInput(uint32 Step, FGameplayTag Input, ECTComboInput Type)
{
    if (IsActive() && Step == ComboStepSerial && ActiveStep.IsValid())
    {
        ActiveStep->SubmitReservedInput(*this, Input, Type);
    }
}

void UCTGA_MeleeCombo::CancelChargeInput(FGameplayTag ChargedInput)
{
    if (BufferedInput == ChargedInput)
    {
        BufferedInput = {};
    }
    if (const auto* Row = GetAttackRow(); Row && Row->ChargeInput == ChargedInput)
    {
        FinishCharging(true);
    }
}

void UCTGA_MeleeCombo::FinishCharging(bool bCancel)
{
    if (!IsActive() || !ActiveStep.IsValid() || !ActiveStep->IsCharging())
    {
        return;
    }
    if (!GetCurrentActorInfo()->IsNetAuthority())
    {
        ServerFinishCharge(GetCurrentActivationInfo().GetActivationPredictionKey(), ActiveStepKey, CurrentRow, bCancel);
    }
    if (bCancel)
    {
        CancelAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false);
    }
    else
    {
        bChargeReleased = true;
    }
}

void UCTGA_MeleeCombo::ServerFinishCharge_Implementation(FPredictionKey ActivationKey,
    FPredictionKey StepKey, FName Row, bool bCancel)
{
    if (IsActive() && CurrentRow == Row && ActiveStepKey == StepKey &&
        ActivationKey == GetCurrentActivationInfo().GetActivationPredictionKey())
    {
        FinishCharging(bCancel);
    }
}

bool UCTGA_MeleeCombo::MakeHitData(const FGameplayAbilityActorInfo&, int32 HitIndex, FCTHitData& Out) const
{
    const auto* Row = GetAttackRow();
    if (!Row || HitIndex < 0)
    {
        return false;
    }
    Out = Row->ComposeHit(HitIndex);
    return true;
}

bool UCTGA_MeleeCombo::MakeHitPayload(const FGameplayAbilityActorInfo& Info, int32 HitIndex, FCTHitPayload& Out) const
{
    Out = {};
    auto* ASC = Info.AbilitySystemComponent.Get();
    if (!ASC || !Info.IsNetAuthority() || !MakeHitData(Info, HitIndex, Out.HitData))
    {
        return false;
    }
    const FCTHitData& Attack = Out.HitData;
    const auto DamageEffect = Attack.DamageEffect ? Attack.DamageEffect : DefaultDamageEffect;
    if (!DamageEffect)
    {
        UE_LOG(LogTemp, Warning, TEXT("%s: no damage Gameplay Effect configured for combo row %s."),
            *GetNameSafe(GetClass()), *CurrentRow.ToString());
        return false;
    }
    auto Context = ASC->MakeEffectContext();
    Context.AddSourceObject(this);
    Out.DamageSpec = ASC->MakeOutgoingSpec(DamageEffect, GetAbilityLevel(), Context);
    if (!Out.DamageSpec.IsValid())
    {
        return false;
    }
    auto& Spec = *Out.DamageSpec.Data;
    for (const auto& Pair : Attack.SetByCaller)
    {
        Spec.SetSetByCallerMagnitude(Pair.Key, Pair.Value);
    }
    Spec.SetSetByCallerMagnitude(CTGameplayTags::DamageMultiplier, Attack.DamageMultiplier);
    Out.AttackTags = Attack.AttackTags;
    if (Attack.Reaction.Strength.IsValid())
    {
        Out.AttackTags.AddTag(Attack.Reaction.Strength);
    }
    Out.HitCue = Attack.HitCue;
    Out.HitIndex = HitIndex;
    Out.SourceObject = const_cast<UCTGA_MeleeCombo*>(this);
    return true;
}

bool UCTGA_MeleeCombo::EnterAttack(const FGAEExecutionContext& Context)
{
    ++ComboStepSerial;
    InputReservedUntil = 0;
    bChargeReleased = false;
    if (bRestoreRow)
    {
        CurrentRow = ConfirmedRow;
        ActiveStepKey = ConfirmedStepKey;
        bRestoreRow = false;
        RestoreAt = ConfirmedAt;
    }
    else if (FindComboEdge(GetStateMachineInstance().LastTransition))
    {
        CurrentRow = StagedRow;
        ActiveStepKey = Context.ASC->ScopedPredictionKey;
    }
    else if (ComboTable && Context.Event.bHasGameplayEvent)
    {
        CurrentRow = FCTAttackRow::ResolveEntry(*ComboTable, Context.Event.Tag, GetComboTags());
        ConfirmedRow = CurrentRow;
        ConfirmedStepKey = ActiveStepKey = GetCurrentActivationInfo().GetActivationPredictionKey();
        ConfirmedAt = GetWorld()->GetTimeSeconds();
    }
    StagedRow = NAME_None;
    TransitionTags.Reset();
    return !CurrentRow.IsNone();
}

void UCTGA_MeleeCombo::OnPredictedTransitionSent(int32 TransitionIndex, int32 Sequence)
{
    FRowPrediction& Prediction = RowHistory.Add(Sequence);
    Prediction.Before = CurrentRow;
    Prediction.SentAt = GetWorld()->GetTimeSeconds();
    Prediction.StepKey = GetAbilitySystemComponentFromActorInfo()->ScopedPredictionKey;
    if (FindComboEdge(TransitionIndex))
    {
        Prediction.After = StagedRow;
        Prediction.Tags = TransitionTags;
    }
}

bool UCTGA_MeleeCombo::OnPredictedTransitionAcknowledged(int32 TransitionIndex, int32 Sequence)
{
    FRowPrediction Prediction;
    if (!RowHistory.RemoveAndCopyValue(Sequence, Prediction))
    {
        return false;
    }
    const auto* Transition = FindComboEdge(TransitionIndex);
    if (!Transition)
    {
        return false;
    }
    const FName Next = Prediction.Before == ConfirmedRow ? Prediction.After :
        ResolveFrom(ConfirmedRow, {Transition->Input, Transition->Type}, Prediction.Tags);
    if (Next.IsNone())
    {
        FailCorrection();
        return false;
    }
    ConfirmedRow = Next;
    ConfirmedStepKey = Prediction.StepKey;
    ConfirmedAt = Prediction.SentAt;
    if (bResolvingAfterCorrection)
    {
        bResolvingAfterCorrection = !RowHistory.IsEmpty();
        bRestoreRow = CurrentRow != ConfirmedRow;
        return bRestoreRow;
    }
    return false;
}

void UCTGA_MeleeCombo::OnStateCorrected(int32 AcknowledgedSequence)
{
    if (!RowHistory.Remove(AcknowledgedSequence) || ConfirmedRow.IsNone())
    {
        FailCorrection();
        return;
    }
    bResolvingAfterCorrection = !RowHistory.IsEmpty();
    bRestoreRow = true;
}

void UCTGA_MeleeCombo::FailCorrection()
{
    EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, true);
}
