#include "Defense/CTGA_Defense.h"
#include "CTAssetPaths.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/CTCombatAttributes.h"
#include "CTGameplayTags.h"
#include "Defense/CTDefenseActions.h"
#include "Defense/CTDefenseLibrary.h"
#include "Hitbox/CTHitLibrary.h"
#include "LockOn/CTLockOnComponent.h"
#include "GameFramework/PlayerController.h"

void UCTGA_Defense::AddEventTrigger(FGameplayTag Tag)
{
    auto& Trigger = AbilityTriggers.AddDefaulted_GetRef();
    Trigger.TriggerTag = Tag;
    Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
}

void UCTGA_Defense::AddDefenseRestrictions()
{
    using namespace CTGameplayTags;
    for (FGameplayTag Tag : {ForceStrafe.GetTag(), ForceWalk.GetTag(), NoJump.GetTag()})
    {
        ActivationOwnedTags.AddTag(Tag);
    }
    for (FGameplayTag Tag : {Dead.GetTag(), HitReactLocked.GetTag(), DodgeLocked.GetTag(), AttackUncancelable.GetTag(),
        Staggered.GetTag(), Counter.GetTag(), BlockBroken.GetTag()})
    {
        ActivationBlockedTags.AddTag(Tag);
    }
    bServerRespectsRemoteAbilityCancellation = false;
}

void UCTGA_Defense::UpdateWindow(const UAnimSequenceBase* Animation, int32 Playback, ECTDefenseWindow Window, bool bBegin)
{
    if (auto* Action = ActiveAction.Get())
    {
        Action->UpdateWindow(Animation, Playback, Window, bBegin);
    }
}

UCTGA_Block::UCTGA_Block()
{
    using namespace CTGameplayTags;
    SetAssetTags(FGameplayTagContainer(AbilityBlock));
    AddDefenseRestrictions();
    ActivationBlockedTags.AddTag(Parrying);
    CancelAbilitiesWithTag.AddTag(AbilityAttack);
    AddEventTrigger(InputBlock);
    AddEventTrigger(BlockResume);
}

bool UCTGA_Block::AcceptsInputTag(FGameplayTag InputTag) const
{
    return InputTag == CTGameplayTags::InputBlock;
}

bool UCTGA_Block::CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* RelevantTags) const
{
    const AActor* Avatar = Info ? Info->AvatarActor.Get() : nullptr;
    const auto* ASC = Info ? Cast<UCTAbilitySystemComponent>(Info->AbilitySystemComponent.Get()) : nullptr;
    return Avatar && ASC && Avatar->GetWorld()->GetTimeSeconds() >= ASC->GetGuardBrokenUntil() && !IsActive() &&
        Super::CanActivateAbility(Handle, Info, SourceTags, TargetTags, RelevantTags);
}

void UCTGA_Block::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
    const auto* ASC = Cast<UCTAbilitySystemComponent>(Info->AbilitySystemComponent.Get());
    bAllowPerfectBlock = ASC && GetWorld()->GetTimeSeconds() - ASC->GetLastBlockReleasedTime() >= RepressLockout;
    bResumeBlock = Event && Event->EventTag == CTGameplayTags::BlockResume;
    Super::ActivateAbility(Handle, Info, ActivationInfo, Event);
}

UCTGA_Parry::UCTGA_Parry()
{
    using namespace CTGameplayTags;
    SetAssetTags(FGameplayTagContainer(AbilityParry));
    AddDefenseRestrictions();
    ActivationRequiredTags.AddTag(Blocking);
    ActivationOwnedTags.AddTag(Parrying);
    CancelAbilitiesWithTag.AddTag(AbilityBlock);
    AddEventTrigger(InputParry);
}

bool UCTGA_Parry::CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* RelevantTags) const
{
    const auto* ASC = Info ? Cast<UCTAbilitySystemComponent>(Info->AbilitySystemComponent.Get()) : nullptr;
    return ASC && ASC->IsInputTagHeld(CTGameplayTags::InputBlock) && ASC->HasMatchingGameplayTag(CTGameplayTags::Blocking)
        && Super::CanActivateAbility(Handle, Info, SourceTags, TargetTags, RelevantTags);
}

void UCTGA_Parry::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
    bSucceeded = false;
    Super::ActivateAbility(Handle, Info, ActivationInfo, Event);
}

bool UCTGA_Parry::HasOpenWindow() const
{
    return IsActive() && !bSucceeded && ActiveAction.IsValid() && ActiveAction->IsParryWindowOpen();
}

void UCTGA_Parry::ConfirmParry()
{
    auto* ASC = GetAbilitySystemComponentFromActorInfo();
    if (!ASC || !IsActive() || bSucceeded || !ASC->IsOwnerActorAuthoritative()) return;
    bSucceeded = true;
}

void UCTGA_Parry::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEnd, bool bCancelled)
{
    const bool bEnding = IsEndAbilityValid(Handle, Info) && ScopeLockCount == 0;
    Super::EndAbility(Handle, Info, ActivationInfo, bReplicateEnd, bCancelled);
    if (bEnding && !IsActive() && !bCancelled)
    {
        CTDefenseLibrary::TryResumeGuard(Info->AvatarActor.Get());
    }
}

UCTGA_ParriedReaction::UCTGA_ParriedReaction()
{
    using namespace CTGameplayTags;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
    SetAssetTags(FGameplayTagContainer(AbilityParriedReaction));
    ActivationBlockedTags.AddTag(Dead);
    ActivationBlockedTags.AddTag(Counter);
    for (FGameplayTag Tag : {Counter.GetTag(), Invulnerable.GetTag(), Untargetable.GetTag(), HitReactLocked.GetTag()})
    {
        ActivationOwnedTags.AddTag(Tag);
    }
    CancelAbilitiesWithTag.AddTag(AbilityRoot);
    AddEventTrigger(Parried);
}

void UCTGA_ParriedReaction::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
    const auto* Data = Event ? Event->TargetData.Get(0) : nullptr;
    const auto* CounterData = Data && Data->GetScriptStruct() == FCTParryTargetData::StaticStruct() ? static_cast<const FCTParryTargetData*>(Data) : nullptr;
    const auto* Row = CounterData ? CTDefenseLibrary::FindCounter(CounterData->CounterRow) : nullptr;
    Defender = Event ? const_cast<AActor*>(Event->Instigator.Get()) : nullptr;
    UE_LOG(LogTemp,Verbose,TEXT("CTReaction net=%d local=%d row=%d defender=%s PC=%s"),Info->IsNetAuthority(),Info->IsLocallyControlled(),Row!=nullptr,*GetNameSafe(Defender.Get()),*GetNameSafe(Info->PlayerController.Get()));
    if (!Row || !Defender.IsValid())
    {
        EndAbility(Handle, Info, ActivationInfo, true, true);
        return;
    }
    // Restore normal locomotion flags before the control lock saves them.
    if (auto* Avatar = Info->AvatarActor.Get())
    {
        VictimLockOn = Avatar->FindComponentByClass<UCTLockOnComponent>();
        if (VictimLockOn.IsValid()) VictimLockOn->SetCounterVictim(true);
    }
    CounterControl.Acquire(Info->AvatarActor.Get());
    CounterDefinition = *Row;
    AlignmentData = *CounterData;
    bDamageApplied = bAlignmentFailed = false;
    Super::ActivateAbility(Handle, Info, ActivationInfo, Event);
}

void UCTGA_ParriedReaction::ApplyCounterDamage()
{
    auto* ASC = Cast<UCTAbilitySystemComponent>(GetAbilitySystemComponentFromActorInfo());
    const auto* Row = GetCounterRow();
    if (bDamageApplied || !ASC || !ASC->IsOwnerActorAuthoritative() || !Row)
    {
        return;
    }
    bDamageApplied = true;
    AActor* Source = GetDefender();
    AActor* Victim = ASC->GetAvatarActor();
    const auto Health = UCTCombatAttributes::GetHealthAttribute();
    const float Before = ASC->GetNumericAttribute(Health);
    const auto Cue = IsValid(Victim) ? CTDefenseLibrary::MakeHeavyHitCue(Source, *Victim) : FGameplayCueParameters();
    auto* SourceASC = UCTHitLibrary::FindAbilitySystem(Source);
    auto* Effect = LoadClass<UGameplayEffect>(nullptr, *CTAssetPaths::Resolve(TEXT("Effects/GE_ParryCounterDamage.GE_ParryCounterDamage_C")));
    ASC->ApplyPairedImpact(SourceASC ? *SourceASC : *ASC, Effect, Row->HealthDamage, Row->PostureDamage);
    if (IsValid(Victim) && ASC->GetNumericAttribute(Health) < Before)
    {
        ASC->MulticastHitCue(Victim, CTGameplayTags::CueExecution, Cue, nullptr);
    }
    CTDefenseLibrary::ApplyDefenseEffect(Source, *ASC, TEXT("GE_PostureRegenDelay"));
    ASC->MulticastCounterHitStop(Source, Row->ImpactCameraShake, Row->ImpactShakeScale);
}

void UCTGA_ParriedReaction::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEnd, bool bCancelled)
{
    const bool bEnding = IsEndAbilityValid(Handle, Info) && ScopeLockCount == 0;
    auto* ASC = Info ? Cast<UCTAbilitySystemComponent>(Info->AbilitySystemComponent.Get()) : nullptr;
    if (bEnding && !bCancelled)
    {
        ApplyCounterDamage();
    }
    Super::EndAbility(Handle, Info, ActivationInfo, bReplicateEnd, bCancelled);
    if (bEnding && !IsActive())
    {
        CounterControl.Release();
        if (VictimLockOn.IsValid()) VictimLockOn->SetCounterVictim(false);
        VictimLockOn.Reset();
    }
    if (bEnding && ASC && !IsActive())
    {
        const bool bAlreadyDown = CounterDefinition.bVictimEndsDown && !bAlignmentFailed;
        const FGameplayTag DownedTag = bAlreadyDown ? CounterDefinition.VictimTag : FGameplayTag();
        CounterDefinition = {};
        Defender.Reset();
        if (!ASC->FinishDeferredCounterDeath(DownedTag))
        {
            // Getting up consumes the knockdown. Do not stagger again for the same hit.
            if (bAlreadyDown && !bCancelled && ASC->IsOwnerActorAuthoritative() &&
                !ASC->HasMatchingGameplayTag(CTGameplayTags::Dead) &&
                ASC->GetNumericAttribute(UCTCombatAttributes::GetHealthAttribute()) > 0.f)
            {
                CTDefenseLibrary::RestoreBrokenPosture(*ASC);
            }
            else
            {
                CTDefenseLibrary::TryStagger(*ASC);
            }
        }
    }
}

UCTGA_Stagger::UCTGA_Stagger()
{
    using namespace CTGameplayTags;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
    SetAssetTags(FGameplayTagContainer(AbilityStagger));
    for (FGameplayTag Tag : {Dead.GetTag(), Staggered.GetTag(), Counter.GetTag()})
    {
        ActivationBlockedTags.AddTag(Tag);
    }
    ActivationOwnedTags.AddTag(HitReactLocked);
    ActivationOwnedTags.AddTag(PostureRegenBlocked);
    CancelAbilitiesWithTag.AddTag(AbilityAttack);
    CancelAbilitiesWithTag.AddTag(AbilityHitReact);
    CancelAbilitiesWithTag.AddTag(AbilityBlock);
    CancelAbilitiesWithTag.AddTag(AbilityParry);
    AddEventTrigger(Stagger);
}

void UCTGA_Stagger::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
    StaggerEndsAt = GetWorld()->GetTimeSeconds() + StaggerDuration;
    if (Info->IsNetAuthority())
    {
        auto* ASC = Info->AbilitySystemComponent.Get();
        auto* Effect = LoadClass<UGameplayEffect>(nullptr, *CTAssetPaths::Resolve(TEXT("Effects/GE_StaggerDamageTaken.GE_StaggerDamageTaken_C")));
        const auto Spec = Effect ? ASC->MakeOutgoingSpec(Effect, 1.f, ASC->MakeEffectContext()) : FGameplayEffectSpecHandle();
        if (Spec.IsValid())
        {
            Spec.Data->SetDuration(FMath::Max(UE_KINDA_SMALL_NUMBER, StaggerDuration), true);
            ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data);
        }
    }
    Super::ActivateAbility(Handle, Info, ActivationInfo, Event);
}
