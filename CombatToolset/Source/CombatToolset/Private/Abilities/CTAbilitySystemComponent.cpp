#include "Abilities/CTAbilitySystemComponent.h"
#include "CTAssetPaths.h"
#include "Misc/PackageName.h"
#include "Animation/CTCombatAnimSet.h"
#include "Defense/CTGA_Defense.h"

#include "Abilities/CTAbilitySet.h"
#include "Ability/GAEGameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Hitbox/CTHitLibrary.h"
#include "Hitbox/CTHitboxComponent.h"
#include "Hitbox/CTHitboxSettings.h"
#include "Hitbox/CTHitReports.h"
#include "HitReact/CTGA_HitReact.h"
#include "Equipment/CTEquipmentComponent.h"
#include "CTGameplayTags.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Defense/CTDefenseActions.h"
#include "Input/CTInputEventPayloadProvider.h"
#include "Net/UnrealNetwork.h"

UCTAbilitySystemComponent::UCTAbilitySystemComponent()
{
    SetIsReplicatedByDefault(true);
    const FString Package = CTAssetPaths::Resolve(TEXT("DT_Executions"));
    if (FPackageName::DoesPackageExist(Package))
    {
        Execution.DataTable = LoadObject<UDataTable>(nullptr, *(Package + TEXT(".DT_Executions")));
    }
    Execution.RowName = TEXT("Execution01");
}

void UCTAbilitySystemComponent::QueueHitReport(const FCTHitReport& Report)
{
    if (QueuedHits.IsEmpty())
    {
        ReportTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::FlushHitReports);
    }
    QueuedHits.Add(Report);
}

void UCTAbilitySystemComponent::FlushHitReports()
{
    const TArray<FCTHitReport> Hits = MoveTemp(QueuedHits);
    QueuedHits.Reset();
    const int32 Limit = FMath::Clamp(GetDefault<UCTHitboxSettings>()->MaxReportsPerRPC, 1, 32);
    for (int32 Start = 0; Start < Hits.Num(); Start += Limit)
    {
        const int32 Count = FMath::Min(Limit, Hits.Num() - Start);
        const TArray<FCTHitReport> Batch(Hits.GetData() + Start, Count);
        ServerReportHits(Batch);
    }
}

bool UCTAbilitySystemComponent::HasPendingVictimHit() const
{
    const auto* Sources = GetWorld()->GetSubsystem<UCTHitReports>();
    return Sources && Sources->HasPendingVictimHit(GetAvatarActor());
}

void UCTAbilitySystemComponent::InternalServerTryActivateAbility(FGameplayAbilitySpecHandle Handle, bool bInputPressed,
    const FPredictionKey& Key, const FGameplayEventData* Event)
{
    if (Event && Event->EventTag == CTGameplayTags::HitReact && HasPendingVictimHit())
    {
        // The hit RPC has arrived but its source may still be waiting for the host montage notify.
        if (DeferredHitReactions.IsEmpty())
        {
            GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::ResumePendingHitReactions);
        }
        auto& Deferred = DeferredHitReactions.AddDefaulted_GetRef();
        Deferred.Handle = Handle;
        Deferred.Key = Key;
        Deferred.Event = *Event;
        Deferred.bInputPressed = bInputPressed;
        return;
    }
    Super::InternalServerTryActivateAbility(Handle, bInputPressed, Key, Event);
}

void UCTAbilitySystemComponent::ResumePendingHitReactions()
{
    if (HasPendingVictimHit())
    {
        GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::ResumePendingHitReactions);
        return;
    }
    const auto Reactions = MoveTemp(DeferredHitReactions);
    DeferredHitReactions.Reset();
    for (const auto& Deferred : Reactions)
    {
        Super::InternalServerTryActivateAbility(Deferred.Handle, Deferred.bInputPressed, Deferred.Key, &Deferred.Event);
    }
}

void UCTAbilitySystemComponent::ServerReportHits_Implementation(const TArray<FCTHitReport>& Reports)
{
    auto* Pawn = Cast<APawn>(GetAvatarActor());
    auto* Sources = GetWorld()->GetSubsystem<UCTHitReports>();
    if (Pawn && Sources && Reports.Num() <= FMath::Clamp(GetDefault<UCTHitboxSettings>()->MaxReportsPerRPC, 1, 32))
    {
        for (const auto& Report : Reports)
        {
            Sources->Receive(Pawn, Report);
        }
    }
}

void UCTAbilitySystemComponent::MulticastHitCue_Implementation(AActor* Target, FGameplayTag Tag,
    const FGameplayCueParameters& Cue, APawn* Reporter)
{
    if (!Reporter || !Reporter->IsLocallyControlled() || GetWorld()->GetNetMode() != NM_Client)
    {
        UCTHitLibrary::PlayHitCue(Target, Tag, Cue);
    }
}

void UCTAbilitySystemComponent::MulticastTargetArea_Implementation(AActor* Attacker, UAnimSequenceBase* Animation,
    int32 HitIndex, const FCTAreaQuery& Area, FVector_NetQuantize Center, FRotator Rotation, int64 SourceSerial)
{
    if (GetWorld()->GetNetMode() == NM_Client && IsValid(Attacker))
    {
        if (auto* Hitbox = Attacker->FindComponentByClass<UCTHitboxComponent>())
        {
            Hitbox->DetectRemoteTargetArea(Animation, HitIndex, Area, FTransform(Rotation, Center), SourceSerial);
        }
    }
}

void UCTAbilitySystemComponent::ApplyHitStop(float Seconds, int32 ExpectedMontageInstance)
{
    UAnimInstance* Anim = AbilityActorInfo.IsValid() ? AbilityActorInfo->GetAnimInstance() : nullptr;
    const auto* Montage = GetCurrentMontage();
    const auto* Instance = Anim && Montage ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
    if (Seconds <= 0.f || !FMath::IsFinite(Seconds) || !Instance ||
        (ExpectedMontageInstance != INDEX_NONE && Instance->GetInstanceID() != ExpectedMontageInstance))
    {
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    if (StoppedMontageInstance != Instance->GetInstanceID())
    {
        if (Instance->GetPlayRate() <= 0.f)
        {
            return;
        }
        StoppedMontageInstance = Instance->GetInstanceID();
        OriginalMontageRate = Instance->GetPlayRate();
        HitStopStartedAt = Now;
        HitStopEndsAt = Now;
        if (IsOwnerActorAuthoritative())
        {
            CurrentMontageSetPlayRate(0.f);
        }
        else
        {
            Anim->Montage_SetPlayRate(Montage, 0.f);
        }
    }
    const double End = HitStopStartedAt + Seconds;
    if (End > HitStopEndsAt)
    {
        HitStopEndsAt = End;
        GetWorld()->GetTimerManager().SetTimer(HitStopTimer, this, &ThisClass::RestoreHitStop,
            FMath::Max(UE_SMALL_NUMBER, static_cast<float>(End - Now)), false);
    }
}

void UCTAbilitySystemComponent::RestoreHitStop()
{
    const int32 Stopped = StoppedMontageInstance;
    StoppedMontageInstance = INDEX_NONE;
    UAnimInstance* Anim = AbilityActorInfo.IsValid() ? AbilityActorInfo->GetAnimInstance() : nullptr;
    const auto* Montage = GetCurrentMontage();
    const auto* Instance = Anim && Montage ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
    if (Instance && Instance->GetInstanceID() == Stopped && Instance->GetPlayRate() == 0.f)
    {
        if (IsOwnerActorAuthoritative())
        {
            CurrentMontageSetPlayRate(OriginalMontageRate);
        }
        else
        {
            Anim->Montage_SetPlayRate(Montage, OriginalMontageRate);
        }
    }
}

void UCTAbilitySystemComponent::MulticastCounterHitStop_Implementation(AActor* Defender, UCameraShakeAsset* Shake, float ShakeScale)
{
    UCTCounterCameraModifier::PlayImpact(Defender, Shake, ShakeScale);
    ApplyHitStop(.12f);
    if (auto* Other = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Defender));
        Other && Other->HasMatchingGameplayTag(CTGameplayTags::Counter))
    {
        Other->ApplyHitStop(.12f);
    }
}

void UCTAbilitySystemComponent::ClientAbortCounter_Implementation()
{
    if (auto* Parry = Cast<UCTGA_Parry>(GetAnimatingAbility()); Parry && Parry->GetCurrentStateName() == TEXT("Counter"))
    {
        FGameplayTagContainer Tags(CTGameplayTags::AbilityParry);
        CancelAbilities(&Tags);
    }
}

void UCTAbilitySystemComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UCTAbilitySystemComponent, TeamId);
    DOREPLIFETIME(UCTAbilitySystemComponent, LifeVisual);
}

void UCTAbilitySystemComponent::NotifyConfirmedHit(AActor* Attacker, const FCTHitReactionParams& Params, FVector Origin, bool bServer, bool bDirectMelee)
{
    AActor* Victim = GetAvatarActor();
    if (bExecuting || HasMatchingGameplayTag(CTGameplayTags::Counter) ||
        !IsValid(Victim) || HasMatchingGameplayTag(CTGameplayTags::Dead) ||
        (!bServer && (!AbilityActorInfo.IsValid() || !AbilityActorInfo->IsLocallyControlled())))
    {
        return;
    }
    FCTHitReactionParams Reaction = Params;
    Reaction.MeleeForward = bDirectMelee && IsValid(Attacker) && Attacker->IsA<APawn>()
        ? Attacker->GetActorForwardVector().GetSafeNormal2D() : FVector::ZeroVector;
    FCTHitReactTargetData Data;
    for (const auto& Spec : GetActivatableAbilities())
    {
        auto* Ability = Spec.GetPrimaryInstance();
        if (Ability && Ability->Implements<UCTHitReactor>() && Ability->GetAssetTags().HasTag(CTGameplayTags::AbilityHitReact))
        {
            Data = ICTHitReactor::Execute_BuildHitReaction(Ability, Victim, Reaction, Origin);
            break;
        }
    }
    if (!Data.IsValidReaction())
    {
        return;
    }
    FGameplayEventData Event;
    Event.EventTag = CTGameplayTags::HitReact;
    Event.Instigator = Attacker;
    Event.Target = Victim;
    Event.TargetData.Add(new FCTHitReactTargetData(Data));
    if (bServer && AbilityActorInfo.IsValid() && !AbilityActorInfo->IsLocallyControlled() &&
        Cast<APawn>(Victim) && CastChecked<APawn>(Victim)->IsPlayerControlled())
    {
        ClientHitReact(Event);
    }
    else
    {
        if (!bServer)
        {
            GetWorld()->GetTimerManager().ClearTimer(ReportTimer);
            FlushHitReports();
        }
        ClientHitReact_Implementation(Event);
    }
}

void UCTAbilitySystemComponent::ClientHitReact_Implementation(const FGameplayEventData& Event)
{
    if (bExecuting || HasMatchingGameplayTag(CTGameplayTags::Counter)) return;
    FScopedPredictionWindow Prediction(this, true);
    HandleGameplayEvent(CTGameplayTags::HitReact, &Event);
}

void UCTAbilitySystemComponent::NotifyDeath(const FGameplayEffectContextHandle& Cause)
{
    if (!IsOwnerActorAuthoritative() || HasMatchingGameplayTag(CTGameplayTags::Dead) || !GetAvatarActor())
    {
        return;
    }
    TSubclassOf<UGameplayEffect> Effect;
    for (const auto& Spec : GetActivatableAbilities())
    {
        if (Spec.IsActive() && Spec.Ability && Spec.Ability->IsA<UCTGA_ParriedReaction>())
        {
            PendingCounterDeath = Cause;
            return;
        }
        if (const auto* Death = Cast<UCTGA_Death>(Spec.Ability))
        {
            Effect = Death->DeathEffect;
        }
    }
    if (!Effect)
    {
        return;
    }
    const auto Spec = MakeOutgoingSpec(Effect, 1.f, MakeEffectContext());
    if (!Spec.IsValid() || !ApplyGameplayEffectSpecToSelf(*Spec.Data).WasSuccessfullyApplied())
    {
        return;
    }
    FGameplayEventData Death;
    Death.EventTag = CTGameplayTags::CombatKilled;
    if (LifeVisual.DownedMontage) Death.TargetTags.AddTag(CTGameplayTags::Counter);
    Death.Instigator = Cause.GetEffectCauser() ? Cause.GetEffectCauser() : Cause.GetOriginalInstigator();
    Death.Target = GetAvatarActor();
    Death.ContextHandle = Cause;
    const auto* Equipment = UCTEquipmentComponent::FindEquipment(GetAvatarActor());
    // The paired animation owns the final pose. A generic death loop would snap the body upright.
    if (const auto* Config = Equipment ? Equipment->GetHitReactionConfig() : nullptr; Config && !bExecuting && !LifeVisual.DownedMontage)
    {
        Death.OptionalObject = UCTCombatAnimSet::ForActor<UAnimMontage>(GetAvatarActor(), Config->DeathTag);
    }
    GrantPlayerRespawn();
    HandleGameplayEvent(Death.EventTag, &Death);
}

bool UCTAbilitySystemComponent::FinishDeferredCounterDeath(FGameplayTag DownedTag)
{
    if (!PendingCounterDeath.IsValid())
    {
        return false;
    }
    const FGameplayEffectContextHandle Cause = PendingCounterDeath;
    PendingCounterDeath = {};
    LifeVisual.DownedMontage = DownedTag.IsValid()
        ? UCTCombatAnimSet::ForActor<UAnimMontage>(GetAvatarActor(), DownedTag) : nullptr;
    NotifyDeath(Cause);
    return true;
}

void UCTAbilitySystemComponent::OnDeadTagChanged(FGameplayTag, int32 Count)
{
    if (Count > 0)
    {
        RefreshFinishTip({}, 0);
        StaggerControl.Release();
        UCTGA_Death::DisableBody(GetAvatarActor());
    }
}

void UCTAbilitySystemComponent::UpdateArmorWindow(const UObject* Notify, const UAnimSequenceBase* Animation,
    int32 Playback, TSubclassOf<UGameplayEffect> Effect, bool bBegin)
{
    if (!IsOwnerActorAuthoritative())
    {
        return;
    }
    const auto Matches = [&](const FArmorWindow& Window)
    {
        return Window.Notify == Notify && Window.Playback == Playback;
    };
    const int32 Index = ArmorWindows.IndexOfByPredicate(Matches);
    if (!bBegin)
    {
        if (ArmorWindows.IsValidIndex(Index))
        {
            const auto Handle = ArmorWindows[Index].Effect;
            ArmorWindows.RemoveAtSwap(Index);
            if (Handle.IsValid())
            {
                RemoveActiveGameplayEffect(Handle, 1);
            }
        }
        return;
    }
    auto* Ability = GetAnimatingAbility();
    auto* Anim = AbilityActorInfo.IsValid() ? AbilityActorInfo->GetAnimInstance() : nullptr;
    const auto* Instance = Anim ? Anim->GetMontageInstanceForID(Playback) : nullptr;
    const auto* Defaults = Effect.GetDefaultObject();
    if (Index != INDEX_NONE || !Ability || !Ability->IsActive() || !Instance || Instance->Montage != Animation ||
        !Defaults || Defaults->DurationPolicy == EGameplayEffectDurationType::Instant)
    {
        return;
    }

    const auto Spec = Ability->MakeOutgoingGameplayEffectSpec(Effect, Ability->GetAbilityLevel());
    if (!Spec.IsValid())
    {
        return;
    }
    // Applying an effect can synchronously end the ability through a tag listener.
    ArmorWindows.Add({Notify, Ability, Playback, {}});
    const auto Handle = ApplyGameplayEffectSpecToSelf(*Spec.Data);
    if (auto* Window = ArmorWindows.FindByPredicate(Matches))
    {
        Window->Effect = Handle;
    }
    else if (Handle.IsValid())
    {
        RemoveActiveGameplayEffect(Handle, 1);
    }
}

void UCTAbilitySystemComponent::OnArmorAbilityEnded(const FAbilityEndedData& Ended)
{
    TArray<FActiveGameplayEffectHandle> Ending;
    for (int32 Index = ArmorWindows.Num() - 1; Index >= 0; --Index)
    {
        if (ArmorWindows[Index].Ability == Ended.AbilityThatEnded)
        {
            Ending.Add(ArmorWindows[Index].Effect);
            ArmorWindows.RemoveAtSwap(Index);
        }
    }
    for (const auto Handle : Ending)
    {
        if (Handle.IsValid())
        {
            RemoveActiveGameplayEffect(Handle, 1);
        }
    }
}

void UCTAbilitySystemComponent::AbilityInputTagPressed(FGameplayTag InputTag)
{
    RouteInputTag(InputTag, true);
}

void UCTAbilitySystemComponent::AbilityInputTagReleased(FGameplayTag InputTag)
{
    HeldInputTags.RemoveTag(InputTag);
    RouteInputTag(InputTag, false);
}

void UCTAbilitySystemComponent::SetInputTagHeld(FGameplayTag InputTag, bool bHeld)
{
    if (bHeld)
    {
        HeldInputTags.AddTag(InputTag);
    }
    else
    {
        HeldInputTags.RemoveTag(InputTag);
    }
}

void UCTAbilitySystemComponent::RouteInputTag(FGameplayTag InputTag, bool bPressed)
{
    if (!InputTag.IsValid() || !AbilityActorInfo.IsValid() || !AbilityActorInfo->IsLocallyControlled())
    {
        return;
    }

    if (bPressed && bExecuting) return;
    if (bPressed && InputTag == CTGameplayTags::InputParry)
    {
        if (auto* Victim = FindExecutionTarget())
        {
            ServerExecute(Victim->GetAvatarActor());
            return;
        }
    }
    if (bPressed)
    {
        HeldInputTags.AddTag(InputTag);
    }
    if (InputTag == CTGameplayTags::InputBlock)
    {
        if (!bPressed)
        {
            LastBlockReleasedAt = GetWorld()->GetTimeSeconds();
        }
        if (!IsOwnerActorAuthoritative())
        {
            ServerSetBlockInputHeld(bPressed);
        }
    }
    FScopedAbilityListLock Lock(*this);
    bool bDelivered = false;
    const ICTInputEventPayloadProvider* PayloadProvider = nullptr;
    TArray<FGameplayAbilitySpecHandle> InactiveBindings;
    for (FGameplayAbilitySpec& Spec : GetActivatableAbilities())
    {
        const bool bBound = Spec.GetDynamicSpecSourceTags().HasTagExact(InputTag);
        if (bBound)
        {
            Spec.InputPressed = bPressed;
        }
        UGAEGameplayAbility* StateAbility = Cast<UGAEGameplayAbility>(Spec.GetPrimaryInstance());
        const auto* Provider = bBound && StateAbility && StateAbility->HasGameplayEventTrigger(InputTag)
            ? Cast<ICTInputEventPayloadProvider>(StateAbility) : nullptr;
        if (Provider && !StateAbility->AcceptsInputTag(InputTag))
        {
            // Event-only bindings retrigger via GAS rather than consuming input on the active instance.
            if (!PayloadProvider)
            {
                PayloadProvider = Provider;
            }
        }
        else if (Spec.IsActive() && StateAbility && (bBound || StateAbility->AcceptsInputTag(InputTag)))
        {
            FGAEEvent Event;
            Event.Source = bPressed ? EGAEEventSource::InputPressed : EGAEEventSource::InputReleased;
            Event.Tag = InputTag;
            bDelivered = true;
            StateAbility->PostStateMachineEvent(Event);
        }
        else if (bBound)
        {
            if (Spec.IsActive())
            {
                bDelivered = true;
                if (bPressed)
                {
                    AbilitySpecInputPressed(Spec);
                }
                else
                {
                    AbilitySpecInputReleased(Spec);
                }
            }
            else if (bPressed && !(StateAbility && StateAbility->HasGameplayEventTrigger(InputTag)))
            {
                InactiveBindings.Add(Spec.Handle);
            }
        }
    }

    if (bPressed && !bDelivered)
    {
        FGameplayEventData Data;
        Data.EventTag = InputTag;
        Data.Instigator = GetAvatarActor();
        Data.Target = GetAvatarActor();
        if (PayloadProvider)
        {
            PayloadProvider->BuildInputEventPayload(*AbilityActorInfo, Data);
        }
        FScopedPredictionWindow Prediction(this, true);
        if (HandleGameplayEvent(InputTag, &Data) == 0)
        {
            for (FGameplayAbilitySpecHandle Handle : InactiveBindings)
            {
                TryActivateAbility(Handle);
            }
        }
    }
}

void UCTAbilitySystemComponent::ServerSetBlockInputHeld_Implementation(bool bHeld)
{
    if (bHeld)
    {
        HeldInputTags.AddTag(CTGameplayTags::InputBlock);
    }
    else
    {
        HeldInputTags.RemoveTag(CTGameplayTags::InputBlock);
        LastBlockReleasedAt = GetWorld()->GetTimeSeconds();
    }
}

void UCTAbilitySystemComponent::InitializeAbilitySystem(AActor* InOwnerActor, AActor* InAvatarActor)
{
    if (!IsRegistered() || !IsValid(InOwnerActor))
    {
        return;
    }
    if (GetOwnerActor() == InOwnerActor && GetAvatarActor() == InAvatarActor)
    {
        TryGrantStartupAbilitySet();
    }
    else
    {
        InitAbilityActorInfo(InOwnerActor, InAvatarActor);
    }
}

void UCTAbilitySystemComponent::InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor)
{
    if (GetAvatarActor() != InAvatarActor)
    {
        StaggerControl.Release();
        ReleaseExecution();
        RefreshFinishTip({}, 0);
        HeldInputTags.Reset();
    }
    Super::InitAbilityActorInfo(InOwnerActor, InAvatarActor);
    TryGrantStartupAbilitySet();
    OnDeadTagChanged(CTGameplayTags::Dead, GetTagCount(CTGameplayTags::Dead));
}

void UCTAbilitySystemComponent::BeginPlay()
{
    Super::BeginPlay();
    TryGrantStartupAbilitySet();
}

void UCTAbilitySystemComponent::OnRegister()
{
    Super::OnRegister();
    ArmorAbilityEnded = OnAbilityEnded.AddUObject(this, &ThisClass::OnArmorAbilityEnded);
    StaggerChanged = RegisterGameplayTagEvent(CTGameplayTags::Staggered).AddUObject(this, &ThisClass::OnStaggerChanged);
    DeadTagChanged = RegisterGameplayTagEvent(CTGameplayTags::Dead).AddUObject(this, &ThisClass::OnDeadTagChanged);
    TryGrantStartupAbilitySet();
}

void UCTAbilitySystemComponent::OnUnregister()
{
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(LifeTimer);
        GetWorld()->GetTimerManager().ClearTimer(VisualTimer);
    }
    ActiveVisual.Reset();
    // GAS clears ability specs on unregister. Attribute sets and their base values persist.
    OnAbilityEnded.Remove(ArmorAbilityEnded);
    RegisterGameplayTagEvent(CTGameplayTags::Staggered).Remove(StaggerChanged);
    StaggerControl.Release();
    ReleaseExecution();
    RefreshFinishTip({}, 0);
    RegisterGameplayTagEvent(CTGameplayTags::Dead).Remove(DeadTagChanged);
    const auto Ending = MoveTemp(ArmorWindows);
    ArmorWindows.Reset();
    for (const FArmorWindow& Window : Ending)
    {
        if (Window.Effect.IsValid())
        {
            RemoveActiveGameplayEffect(Window.Effect, 1);
        }
    }
    Super::OnUnregister();
    bStartupAbilitiesGranted = false;
}

void UCTAbilitySystemComponent::TryGrantStartupAbilitySet()
{
    if (!IsRegistered() || !HasBegunPlay() || !IsValid(StartupAbilitySet) ||
        bStartupAbilitiesGranted || bGrantingStartup || !IsOwnerActorAuthoritative())
    {
        return;
    }

    const AActor* Owner = GetOwnerActor();
    const AActor* Avatar = GetAvatarActor();
    if (!IsValid(Owner) || !IsValid(Avatar) ||
        (Owner == Avatar && Owner->IsA<APlayerState>()))
    {
        // Before possession GAS uses the PlayerState itself as a placeholder avatar.
        return;
    }

    TGuardValue<bool> Guard(bGrantingStartup, true);
    FCTAbilitySetGrantedHandles Grants;
    const bool bApplyStartupData = !bStartupDataApplied;
    if (bApplyStartupData)
    {
        bStartupDataApplied = true;
        StartupAbilitySet->GiveAttributeSets(this, Grants);
        StartupAbilitySet->ApplyEffects(this, Grants, this, /* bAllowInstantEffects */ true);
    }
    if (IsRegistered() && HasBegunPlay())
    {
        bStartupAbilitiesGranted = true;
        StartupAbilitySet->GiveAbilities(this, Grants, this);
        GrantPlayerRespawn();
    }
    if (bApplyStartupData)
    {
        OnStartupDataApplied.Broadcast();
    }
}
