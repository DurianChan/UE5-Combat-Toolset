#include "Dodge/CTGA_Dodge.h"
#include "Animation/CTCombatAnimSet.h"

#include "Abilities/CTCombatAttributes.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "CTGameplayTags.h"
#include "Defense/CTDefenseLibrary.h"
#include "Hitbox/CTHitLibrary.h"
#include "Equipment/CTEquipmentComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"

bool FCTDodgeInputTargetData::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
    MoveInput.NetSerialize(Ar, Map, bOutSuccess);
    Ar << FacingYaw;
    uint8 Strafe = bStrafe ? 1 : 0;
    Ar.SerializeBits(&Strafe, 1);
    if (Ar.IsLoading())
    {
        bStrafe = Strafe != 0;
    }
    bOutSuccess &= !Ar.IsError();
    return true;
}

bool FCTDodgeInputTargetData::IsValidInput() const
{
    return FMath::IsFinite(FacingYaw) && !MoveInput.ContainsNaN() && FMath::IsNearlyZero(MoveInput.Z) &&
        (MoveInput.IsNearlyZero() || FMath::IsNearlyEqual(MoveInput.SizeSquared2D(), 1.0, 0.001));
}

const FCTDodgeInputTargetData* FCTDodgeInputTargetData::Find(const FGameplayEventData* Payload)
{
    const FGameplayAbilityTargetData* Data = Payload ? Payload->TargetData.Get(0) : nullptr;
    return Data && Data->GetScriptStruct() == StaticStruct() ? static_cast<const FCTDodgeInputTargetData*>(Data) : nullptr;
}

UCTGA_Dodge::UCTGA_Dodge()
{
    using namespace CTGameplayTags;
    SetAssetTags(FGameplayTagContainer(AbilityDodge));
    ActivationOwnedTags.AddTag(StateDodging);
    ActivationBlockedTags.AddTag(DodgeLocked);
    ActivationBlockedTags.AddTag(HitReactLocked);
    ActivationBlockedTags.AddTag(Dead);
    CancelAbilitiesWithTag.AddTag(AbilityAttack);
    CancelAbilitiesWithTag.AddTag(AbilityBlock);
    ActivationBlockedTags.AddTag(Counter);
    auto& Trigger = AbilityTriggers.AddDefaulted_GetRef();
    Trigger.TriggerTag = InputDodge;
    Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
    bRetriggerInstancedAbility = true;
    bServerRespectsRemoteAbilityCancellation = false;
}

bool UCTGA_Dodge::IsStrafing_Implementation(const AActor* Avatar) const
{
    const auto* Character = Cast<ACharacter>(Avatar);
    const auto* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    // CMC gives OrientRotationToMovement priority when both switches are set.
    return Movement && !Movement->bOrientRotationToMovement;
}

ECTDodgeDirection UCTGA_Dodge::ResolveDirection(FVector2D MoveInput, float FacingYaw, bool bStrafe, float DeadZone)
{
    const double LengthSquared = MoveInput.SizeSquared();
    if (!FMath::IsFinite(LengthSquared) || !FMath::IsFinite(FacingYaw) || LengthSquared <= 0.0 ||
        LengthSquared < FMath::Square(static_cast<double>(FMath::Max(DeadZone, 0.f))))
    {
        return ECTDodgeDirection::None;
    }
    if (!bStrafe)
    {
        return ECTDodgeDirection::F;
    }
    const double Angle = FMath::RadiansToDegrees(FMath::Atan2(MoveInput.Y, MoveInput.X));
    const double Relative = FRotator::NormalizeAxis(Angle - FRotator::NormalizeAxis(static_cast<double>(FacingYaw)));
    const double Sectors = (Relative + 22.5) / 45.0;
    const double Boundary = FMath::RoundToDouble(Sectors);
    const int32 Sector = FMath::FloorToInt(FMath::IsNearlyEqual(Sectors, Boundary, UE_DOUBLE_SMALL_NUMBER)
        ? Boundary : Sectors);
    return static_cast<ECTDodgeDirection>(static_cast<int32>(ECTDodgeDirection::F) + (Sector + 8) % 8);
}

void UCTGA_Dodge::BuildInputEventPayload(const FGameplayAbilityActorInfo& Info, FGameplayEventData& Payload) const
{
    const auto* Pawn = Cast<APawn>(Info.AvatarActor.Get());
    if (!Pawn)
    {
        return;
    }
    auto* Data = new FCTDodgeInputTargetData();
    Data->FacingYaw = Pawn->GetActorRotation().Yaw;
    Data->bStrafe = IsStrafing(Pawn);
    FVector Input = Pawn->GetPendingMovementInputVector();
    Input.Z = 0.0;
    if (Input.IsNearlyZero())
    {
        Input = Pawn->GetLastMovementInputVector();
        Input.Z = 0.0;
    }
    if (ResolveDirection(FVector2D(Input), Data->FacingYaw, false, InputDeadZone) != ECTDodgeDirection::None)
    {
        // Resolve using the same quantized normal on both peers, even on a sector boundary.
        FVector_NetQuantizeNormal Normal(Input.GetSafeNormal2D());
        FBitWriter Writer(48);
        bool bSuccess = false;
        Normal.NetSerialize(Writer, nullptr, bSuccess);
        FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
        Data->MoveInput.NetSerialize(Reader, nullptr, bSuccess);
    }
    Payload.TargetData.Add(Data);
}

bool UCTGA_Dodge::CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
    FGameplayTagContainer* RelevantTags) const
{
    auto* Character = Info ? Cast<ACharacter>(Info->AvatarActor.Get()) : nullptr;
    const auto* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    const auto* ASC = Info ? Info->AbilitySystemComponent.Get() : nullptr;
    if (!Movement || !Movement->IsMovingOnGround() || !ASC || ASC->HasMatchingGameplayTag(CTGameplayTags::Staggered))
    {
        return false;
    }
    if (const auto* Equipment = UCTEquipmentComponent::FindEquipment(Character))
    {
        const ECTEquipState State = Equipment->GetEquipState();
        if (State == ECTEquipState::Equipping || State == ECTEquipState::Unequipping)
        {
            return false;
        }
    }
    return Super::CanActivateAbility(Handle, Info, SourceTags, TargetTags, RelevantTags);
}

bool UCTGA_Dodge::ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* Info, const FGameplayEventData* Payload) const
{
    const auto* Input = FCTDodgeInputTargetData::Find(Payload);
    return (!Input || Input->IsValidInput()) && Super::ShouldAbilityRespondToEvent(Info, Payload);
}

void UCTGA_Dodge::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData)
{
    const auto* Input = FCTDodgeInputTargetData::Find(TriggerData);
    if (Input && !Input->IsValidInput())
    {
        EndAbility(Handle, Info, ActivationInfo, true, true);
        return;
    }

    const ECTDodgeDirection Direction = Input
        ? ResolveDirection(FVector2D(Input->MoveInput), Input->FacingYaw, Input->bStrafe, 0.f) : ECTDodgeDirection::None;
    const auto* Equipment = UCTEquipmentComponent::FindEquipment(Info->AvatarActor.Get());
    const FCTWeaponRow* Equipped = Equipment && Equipment->GetEquipState() == ECTEquipState::Equipped
        ? Equipment->FindRow(Equipment->GetWeaponInSlot(Equipment->GetActiveSlot())) : nullptr;
    const auto* Selection = Equipped ? Equipped->DodgeMontages.FindTag(Direction) : nullptr;
    if (!Selection && Equipment)
    {
        const FCTWeaponRow* Unarmed = Equipment->FindRow(Equipment->UnarmedRow);
        Selection = Unarmed ? Unarmed->DodgeMontages.FindTag(Direction) : nullptr;
    }
    UAnimMontage* Montage = Selection ? UCTCombatAnimSet::ForActor<UAnimMontage>(Info->AvatarActor.Get(), *Selection) : nullptr;
    if (!Montage || !Info->GetAnimInstance() || !FMath::IsFinite(PlayRate) || PlayRate <= 0.f ||
        !CommitAbility(Handle, Info, ActivationInfo))
    {
        EndAbility(Handle, Info, ActivationInfo, true, true);
        return;
    }
    ActiveMontage = Montage;
    for (const auto& Effect : CommitEffects)
    {
        if (const auto* Default = Effect.GetDefaultObject())
        {
            ApplyGameplayEffectToOwner(Handle, Info, ActivationInfo, Default, GetAbilityLevel(Handle, Info));
        }
    }
    Super::ActivateAbility(Handle, Info, ActivationInfo, TriggerData);
}

void UCTGA_Dodge::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
    const bool bEnding = IsEndAbilityValid(Handle, Info) && ScopeLockCount == 0;
    if (bEnding)
    {
        ClearDodgeTags();
    }
    Super::EndAbility(Handle, Info, ActivationInfo, bReplicateEndAbility, bWasCancelled);
    if (bEnding && !IsActive() && !bWasCancelled)
    {
        CTDefenseLibrary::TryResumeGuard(Info->AvatarActor.Get());
    }
}

void UCTGA_Dodge::SetDodgeTag(FGameplayTag Tag, bool& bOwned, bool bEnable)
{
    if (bOwned != bEnable)
    {
        bOwned = bEnable;
        if (auto* ASC = GetAbilitySystemComponentFromActorInfo())
        {
            if (bEnable)
            {
                ASC->AddLooseGameplayTag(Tag);
            }
            else
            {
                ASC->RemoveLooseGameplayTag(Tag);
            }
        }
    }
}

void UCTGA_Dodge::ClearDodgeTags()
{
    ActivePlaybackId = INDEX_NONE;
    ActiveMontage = nullptr;
    InvulnerableWindows = CancelableWindows = 0;
    SetDodgeTag(CTGameplayTags::Invulnerable, bOwnsInvulnerableTag, false);
    SetDodgeTag(CTGameplayTags::DodgeLocked, bOwnsLockedTag, false);
}

void UCTGA_Dodge::UpdateWindow(const UAnimSequenceBase* Animation, int32 PlaybackId, ECTDodgeWindow Window, bool bBegin)
{
    if (!IsActive() || !ActiveMontage || ActiveMontage != Animation ||
        ActivePlaybackId == INDEX_NONE || ActivePlaybackId != PlaybackId)
    {
        return;
    }
    if (Window == ECTDodgeWindow::Invulnerable)
    {
        InvulnerableWindows = FMath::Max(0, InvulnerableWindows + (bBegin ? 1 : -1));
        const bool bUseInvulnerability = UCTHitLibrary::IsHostOnly() ||
            UCTHitLibrary::IsJudgedLocally(nullptr, GetAvatarActorFromActorInfo());
        SetDodgeTag(CTGameplayTags::Invulnerable, bOwnsInvulnerableTag, InvulnerableWindows > 0 && bUseInvulnerability);
    }
    else if (Window == ECTDodgeWindow::Cancelable)
    {
        CancelableWindows = FMath::Max(0, CancelableWindows + (bBegin ? 1 : -1));
        SetDodgeTag(CTGameplayTags::DodgeLocked, bOwnsLockedTag, CancelableWindows == 0);
    }
}
