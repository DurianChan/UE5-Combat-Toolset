#include "HitReact/CTGA_HitReact.h"
#include "Animation/CTCombatAnimSet.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Core/GAEStateMachineDefinition.h"
#include "Transitions/GAEBuiltinTriggers.h"
#include "CTGameplayTags.h"
#include "Defense/CTDefenseLibrary.h"
#include "Equipment/CTEquipmentComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Hitbox/CTHitLibrary.h"

bool FCTHitReactTargetData::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
    AnimationTag.NetSerialize(Ar, Map, bOutSuccess);
    Ar << Level << Direction << LargeVariant;
    KnockbackDirection.NetSerialize(Ar, Map, bOutSuccess);
    Ar << KnockbackDistance << KnockbackDuration << VictimHitStop << FacingYaw;
    uint8 Face = bFaceSource;
    Ar.SerializeBits(&Face, 1);
    bFaceSource = Face != 0;
    bOutSuccess &= !Ar.IsError();
    return true;
}

bool FCTHitReactTargetData::IsValidReaction() const
{
    return (Level == ECTHitReactLevel::Normal || Level == ECTHitReactLevel::Large) &&
        Direction >= ECTHitDirection::F && Direction <= ECTHitDirection::B && !KnockbackDirection.ContainsNaN() &&
        FMath::IsFinite(KnockbackDistance) && KnockbackDistance >= 0.f &&
        FMath::IsFinite(KnockbackDuration) && KnockbackDuration >= 0.01f &&
        FMath::IsFinite(VictimHitStop) && VictimHitStop >= 0.f && FMath::IsFinite(FacingYaw);
}

const FCTHitReactTargetData* FCTHitReactTargetData::Find(const FGameplayEventData* Event)
{
    const auto* Data = Event ? Event->TargetData.Get(0) : nullptr;
    return Data && Data->GetScriptStruct() == StaticStruct() ? static_cast<const FCTHitReactTargetData*>(Data) : nullptr;
}

UCTGA_HitReact::UCTGA_HitReact()
{
    using namespace CTGameplayTags;
    SetAssetTags(FGameplayTagContainer(AbilityHitReact));
    ActivationOwnedTags.AddTag(StateHitReact);
    ActivationBlockedTags.AddTag(Dead);
    CancelAbilitiesWithTag.AddTag(AbilityStagger);
    ActivationBlockedTags.AddTag(StaggerRecovering);
    ActivationBlockedTags.AddTag(Counter);
    CancelAbilitiesWithTag.AddTag(AbilityBlock);
    CancelAbilitiesWithTag.AddTag(AbilityParry);
    CancelAbilitiesWithTag.AddTag(AbilityAttack);
    CancelAbilitiesWithTag.AddTag(AbilityDodge);
    CancelAbilitiesWithTag.AddTag(AbilityEquip);
    bRetriggerInstancedAbility = true;
    bServerRespectsRemoteAbilityCancellation = false;

    auto& Trigger = AbilityTriggers.AddDefaulted_GetRef();
    Trigger.TriggerTag = HitReact;
    Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;

    NativeMachine = CreateDefaultSubobject<UGAEStateMachineDefinition>(TEXT("HitReactMachine"));
    auto& React = NativeMachine->States.AddDefaulted_GetRef();
    React.Name = TEXT("React");
    React.Completion = EGAECompletionPolicy::All;
    React.Actions.Add(CreateDefaultSubobject<UCTAction_PlayHitReact>(TEXT("PlayHitReact")));
    // Completion queues an event. An explicit exit releases State.HitReact and restores the previous stance.
    auto& Done = NativeMachine->States.AddDefaulted_GetRef();
    Done.Name = TEXT("Done");
    Done.ExitResult = EGAEResult::Succeeded;
    auto& Transition = NativeMachine->Transitions.AddDefaulted_GetRef();
    Transition.From = 0;
    Transition.To = 1;
    Transition.Triggers.Add(CreateDefaultSubobject<UGAETrigger_StateCompleted>(TEXT("ReactionComplete")));
    NativeMachine->Entry = 0;
}

const UGAEStateMachineDefinition* UCTGA_HitReact::ResolveStateMachineDefinition() const
{
    if (const auto* Compiled = Super::ResolveStateMachineDefinition())
    {
        return Compiled;
    }
    return NativeMachine;
}

bool UCTGA_HitReact::ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* Info, const FGameplayEventData* Payload) const
{
    const auto* Data = FCTHitReactTargetData::Find(Payload);
    return Data && Data->IsValidReaction() && Super::ShouldAbilityRespondToEvent(Info, Payload);
}

void UCTGA_HitReact::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEnd, bool bCancelled)
{
    const bool bEnding = IsEndAbilityValid(Handle, Info) && ScopeLockCount == 0;
    Super::EndAbility(Handle, Info, ActivationInfo, bReplicateEnd, bCancelled);
    if (bEnding && !IsActive() && !bCancelled)
    {
        auto* ASC = Cast<UCTAbilitySystemComponent>(Info->AbilitySystemComponent.Get());
        if (ASC && ASC->HasMatchingGameplayTag(CTGameplayTags::Staggered))
            ASC->ResumeStaggerLoop();
        else
            CTDefenseLibrary::TryResumeGuard(Info->AvatarActor.Get());
    }
}

ECTHitDirection UCTGA_HitReact::ResolveDirection(float VictimYaw, FVector TowardSource)
{
    if (TowardSource.IsNearlyZero(UE_SMALL_NUMBER) || TowardSource.SizeSquared2D() <= UE_SMALL_NUMBER)
    {
        return ECTHitDirection::F;
    }
    const double Angle = FRotator::NormalizeAxis(TowardSource.Rotation().Yaw - VictimYaw);
    const double Magnitude = FMath::Abs(Angle);
    constexpr double Tolerance = 1.e-6;
    if (Magnitude <= 30. + Tolerance) return ECTHitDirection::F;
    if (Magnitude <= 75. + Tolerance) return Angle > 0 ? ECTHitDirection::FR : ECTHitDirection::FL;
    if (Magnitude <= 135. + Tolerance) return Angle > 0 ? ECTHitDirection::R : ECTHitDirection::L;
    return ECTHitDirection::B;
}

bool UCTGA_HitReact::CanReact(ECTHitReactLevel Incoming, const FGameplayTagContainer& Tags)
{
    using namespace CTGameplayTags;
    if (Incoming == ECTHitReactLevel::None || Tags.HasTag(Dead) || Tags.HasTag(Invulnerable) ||
        Tags.HasTag(Counter) || Tags.HasTag(StaggerRecovering) ||
        Tags.HasTag(ArmorHeavy) || (Tags.HasTag(ArmorLight) && Incoming == ECTHitReactLevel::Normal))
    {
        return false;
    }
    return !Tags.HasTag(HitReactLarge) || !Tags.HasTag(HitReactLocked) || Incoming == ECTHitReactLevel::Large;
}

FCTHitReactTargetData UCTGA_HitReact::BuildHitReaction_Implementation(AActor* Victim,
    const FCTHitReactionParams& Params, FVector SourceLocation) const
{
    FCTHitReactTargetData Out;
    auto* ASC = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Victim));
    const auto* Equipment = UCTEquipmentComponent::FindEquipment(Victim);
    const auto* Config = Equipment ? Equipment->GetHitReactionConfig() : nullptr;
    if (!ASC || !Config || !IsValid(Victim))
    {
        return Out;
    }
    FGameplayTagContainer Tags;
    ASC->GetOwnedGameplayTags(Tags);
    const ECTHitReactLevel Level = Config->ResolveLevel(Params.Strength);
    if (!CanReact(Level, Tags))
    {
        return Out;
    }

    const FVector TowardSource = (SourceLocation - Victim->GetActorLocation()).GetSafeNormal2D();
    Out.Level = Level;
    Out.Direction = Params.Direction == ECTHitDirection::Auto
        ? ResolveDirection(Victim->GetActorRotation().Yaw, TowardSource) : Params.Direction;
    Out.KnockbackDirection = Config->ResolveKnockbackDirection(TowardSource, Victim->GetActorForwardVector(), Params.MeleeForward);
    Out.KnockbackDistance = FMath::Max(0.f, Params.KnockbackDistance);
    Out.KnockbackDuration = FMath::Max(0.01f, Params.KnockbackDuration);
    Out.VictimHitStop = FMath::Max(0.f, Params.VictimHitStop);
    if (Level == ECTHitReactLevel::Large)
    {
        if (Config->LargeTags.IsEmpty())
        {
            Out.Level = ECTHitReactLevel::None;
            return Out;
        }
        Out.LargeVariant = Config->LargeTags.IsValidIndex(Params.LargeVariant)
            ? Params.LargeVariant : FMath::RandRange(0, Config->LargeTags.Num() - 1);
        Out.bFaceSource = !Tags.HasTag(CTGameplayTags::Staggered) && Config->bFaceSourceOnLarge && !TowardSource.IsNearlyZero();
        Out.FacingYaw = TowardSource.Rotation().Yaw;
    }
    Out.AnimationTag = Config->FindTag(Level, Out.Direction, Out.LargeVariant);
    if (!Out.AnimationTag.IsValid())
    {
        Out.Level = ECTHitReactLevel::None;
    }
    return Out;
}

void UCTGA_HitReact::OpenCancelWindow(const UAnimSequenceBase* Animation, int32 Playback)
{
    if (auto* Action = ActiveAction.Get())
    {
        Action->OpenCancelWindow(Animation, Playback);
    }
}

UCTAction_PlayHitReact::UCTAction_PlayHitReact()
{
    Completion = EGAEMontageCompletion::Completed;
}

void UCTAction_PlayHitReact::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    auto* HitReact = CastChecked<UCTGA_HitReact>(Context.Ability);
    auto* ASC = Cast<UCTAbilitySystemComponent>(Context.ASC);
    const auto* Data = FCTHitReactTargetData::Find(Context.Event.bHasGameplayEvent ? &Context.Event.GameplayEvent : nullptr);
    if (!ASC || !Data || !Data->IsValidReaction())
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    Reaction = *Data;
    const bool bBroken = ASC->HasMatchingGameplayTag(CTGameplayTags::Staggered);
    if (bBroken)
    {
        Reaction.KnockbackDistance = 0.f;
        Reaction.bFaceSource = false;
    }
    if (!Reaction.AnimationTag.IsValid())
    {
        const auto* Equipment = UCTEquipmentComponent::FindEquipment(Context.Avatar);
        const auto* Config = Equipment ? Equipment->GetHitReactionConfig() : nullptr;
        if (Config) Reaction.AnimationTag = Config->FindTag(Reaction.Level, Reaction.Direction, Reaction.LargeVariant);
    }
    Montage = UCTCombatAnimSet::ForActor<UAnimMontage>(Context.Avatar, Reaction.AnimationTag);
    if (!Montage)
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    if (Reaction.Level == ECTHitReactLevel::Large)
    {
        AddTagsScoped(FGameplayTagContainer(CTGameplayTags::HitReactLarge));
    }
    Ability = HitReact;
    HitReact->ActiveAction = this;
    AddTagsScoped(FGameplayTagContainer(CTGameplayTags::HitReactLocked));
    if (Reaction.bFaceSource && Context.Avatar)
    {
        Context.Avatar->SetActorRotation(FRotator(0, Reaction.FacingYaw, 0), ETeleportType::TeleportPhysics);
    }
    Completion = bBroken ? EGAEMontageCompletion::BlendOut : EGAEMontageCompletion::Completed;
    Super::OnEnter_Implementation(Context);
    const auto* Info = Context.GetActorInfo();
    auto* Anim = Info ? Info->GetAnimInstance() : nullptr;
    auto* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
    if (!IsEntered() || !Instance || ASC->GetAnimatingAbility() != HitReact)
    {
        return;
    }
    if (bBroken)
    {
        Instance->PushDisableRootMotion();
    }
    PlaybackId = Instance->GetInstanceID();
    if (Reaction.VictimHitStop > 0.f)
    {
        ASC->ApplyHitStop(Reaction.VictimHitStop, PlaybackId);
        GetWorld()->GetTimerManager().SetTimer(Delay, this, &ThisClass::BeginKnockback, Reaction.VictimHitStop, false);
    }
    else
    {
        BeginKnockback();
    }
}

void UCTAction_PlayHitReact::BeginKnockback()
{
    if (auto* HitReact = Ability.Get(); IsEntered() && HitReact && Reaction.KnockbackDistance > 0.f)
    {
        auto* Task = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(HitReact, TEXT("CTHitReact"),
            Reaction.KnockbackDirection, Reaction.KnockbackDistance / Reaction.KnockbackDuration, Reaction.KnockbackDuration,
            true, nullptr, ERootMotionFinishVelocityMode::MaintainLastRootMotionVelocity, FVector::ZeroVector, 0.f, false);
        TrackTask(Task);
        Task->ReadyForActivation();
        if (auto* Character = Cast<ACharacter>(HitReact->GetAvatarActorFromActorInfo()))
        {
            auto* Movement = Character->GetCharacterMovement();
            KnockbackMovement = Movement;
            PreviousPostConvert = Movement->ProcessRootMotionPostConvertToWorld;
            Movement->ProcessRootMotionPostConvertToWorld.BindUObject(this, &ThisClass::ComposeKnockback);
        }
    }
}

FTransform UCTAction_PlayHitReact::ComposeKnockback(const FTransform& RootMotion, UCharacterMovementComponent* Movement, float DeltaSeconds)
{
    FTransform Result = PreviousPostConvert.IsBound() ? PreviousPostConvert.Execute(RootMotion, Movement, DeltaSeconds) : RootMotion;
    // CMC uses only the animation delta while animation root motion is active. Its source group has
    // already prepared the constant force for this step, including any partial first or last tick.
    if (const auto Source = Movement->GetRootMotionSource(TEXT("CTHitReact"));
        Source && Source->Status.HasFlag(ERootMotionSourceStatusFlags::Prepared))
    {
        Result.AddToTranslation(Source->RootMotionParams.GetRootMotionTransform().GetTranslation() * DeltaSeconds);
    }
    return Result;
}

void UCTAction_PlayHitReact::OpenCancelWindow(const UAnimSequenceBase* Animation, int32 Playback)
{
    if (IsEntered() && Montage == Animation && PlaybackId == Playback && Reaction.Level == ECTHitReactLevel::Normal)
    {
        RemoveTagScoped(CTGameplayTags::HitReactLocked);
        // Return to the broken stance at the authored recovery frame, without playing the standing tail.
        auto* Hit = Ability.Get();
        auto* ASC = Hit ? Hit->GetAbilitySystemComponentFromActorInfo() : nullptr;
        if (ASC && ASC->HasMatchingGameplayTag(CTGameplayTags::Staggered)) FinishAction();
    }
}

void UCTAction_PlayHitReact::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    GetWorld()->GetTimerManager().ClearTimer(Delay);
    if (auto* Movement = KnockbackMovement.Get(); Movement && Movement->ProcessRootMotionPostConvertToWorld.IsBoundToObject(this))
    {
        Movement->ProcessRootMotionPostConvertToWorld = MoveTemp(PreviousPostConvert);
    }
    PreviousPostConvert.Unbind();
    KnockbackMovement.Reset();
    CastChecked<UCTGA_HitReact>(Context.Ability)->ActiveAction.Reset();
    Ability.Reset();
    PlaybackId = INDEX_NONE;
    Super::OnExit_Implementation(Context, Reason);
    Montage = nullptr;
}

UCTGA_Death::UCTGA_Death()
{
    using namespace CTGameplayTags;
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
    SetAssetTags(FGameplayTagContainer(AbilityDeath));
    BlockAbilitiesWithTag.AddTag(AbilityRoot);
    auto& Trigger = AbilityTriggers.AddDefaulted_GetRef();
    Trigger.TriggerTag = CombatKilled;
    Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
}

void UCTGA_Death::DisableBody(AActor* Avatar)
{
    if (auto* Character = Cast<ACharacter>(Avatar))
    {
        Character->GetCharacterMovement()->StopMovementImmediately();
        Character->GetCharacterMovement()->DisableMovement();
        Character->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
    }
}

void UCTGA_Death::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData)
{
    if (auto* ASC = Cast<UCTAbilitySystemComponent>(Info->AbilitySystemComponent.Get()))
    {
        ASC->CancelAbilities(nullptr, nullptr, this);
        SetCanBeCanceled(false);
        DisableBody(Info->AvatarActor.Get());
        if (Info->IsNetAuthority())
        {
            ASC->BeginLifeVisual(DissolveMaterial, BodyDelay, DissolveDuration, false);
        }
        auto* Montage = TriggerData ? Cast<UAnimMontage>(TriggerData->OptionalObject.Get()) : nullptr;
        if (Montage)
        {
            ASC->PlayMontage(this, ActivationInfo, const_cast<UAnimMontage*>(Montage), 1.f);
        }
    }
}
