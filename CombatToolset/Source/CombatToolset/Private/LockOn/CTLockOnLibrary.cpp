#include "LockOn/CTLockOnLibrary.h"

#include "AI/CTCombatAI.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CTGameplayTags.h"
#include "GameFramework/Character.h"
#include "Hitbox/CTHitLibrary.h"
#include "LockOn/CTLockOnComponent.h"
#include "LockOn/CTLockOnInterfaces.h"

FVector FCTLockOnPoint::GetLocation() const
{
    return Component ? Component->GetSocketTransform(Socket).TransformPositionNoScale(Offset) : Offset;
}

bool UCTLockOnLibrary::IsEligibleTarget(const AActor* Owner, AActor* Target, bool bRetainCounterTarget)
{
    if (!IsValid(Target) || Target->IsActorBeingDestroyed() || Target == Owner || !Target->IsA<APawn>() ||
        UCTHitLibrary::GetTeamAttitude(Owner, Target) == ETeamAttitude::Friendly)
    {
        return false;
    }
    const auto* ASC = UCTHitLibrary::FindAbilitySystem(Target);
    if (ASC && (ASC->HasMatchingGameplayTag(CTGameplayTags::Dead) ||
        (ASC->HasMatchingGameplayTag(CTGameplayTags::Untargetable) &&
            !(bRetainCounterTarget && ASC->HasMatchingGameplayTag(CTGameplayTags::Counter)))))
    {
        return false;
    }
    return Target->Implements<UCTLockOnTargetInterface>()
        ? ICTLockOnTargetInterface::Execute_CanBeLockedOn(Target, Owner) : ASC != nullptr;
}

FCTLockOnPoint UCTLockOnLibrary::ResolvePoint(AActor* Target, FName DefaultSocket)
{
    if (!IsValid(Target))
    {
        return {};
    }
    if (Target->Implements<UCTLockOnTargetInterface>())
    {
        FName Socket;
        if (USceneComponent* Component = ICTLockOnTargetInterface::Execute_GetLockOnPoint(Target, Socket);
            IsValid(Component))
        {
            return {Component, Socket};
        }
    }
    if (const auto* Character = Cast<ACharacter>(Target))
    {
        if (auto* Mesh = Character->GetMesh(); Mesh && Mesh->DoesSocketExist(DefaultSocket))
        {
            return {Mesh, DefaultSocket};
        }
        if (auto* Capsule = Character->GetCapsuleComponent())
        {
            return {Capsule, NAME_None, FVector(0, 0, Capsule->GetScaledCapsuleHalfHeight() * 0.3)};
        }
    }
    if (auto* Mesh = Target->FindComponentByClass<USkeletalMeshComponent>(); Mesh && Mesh->DoesSocketExist(DefaultSocket))
    {
        return {Mesh, DefaultSocket};
    }
    return {Target->GetRootComponent(), NAME_None, Target->GetRootComponent() ? FVector::ZeroVector : Target->GetActorLocation()};
}

double UCTLockOnLibrary::ScoreTarget(double Angle, double Distance, double MaxAngle, double MaxDistance,
    double AngleWeight, double DistanceWeight)
{
    return AngleWeight * Angle / FMath::Max(MaxAngle, UE_DOUBLE_SMALL_NUMBER) +
        DistanceWeight * Distance / FMath::Max(MaxDistance, UE_DOUBLE_SMALL_NUMBER);
}

double UCTLockOnLibrary::ScoreSwitch(FVector2D Current, FVector2D Candidate, int32 Direction)
{
    const FVector2D Delta = Candidate - Current;
    return Delta.X * Direction > 0 ? FMath::Abs(Delta.X) + 2 * FMath::Abs(Delta.Y) : TNumericLimits<double>::Max();
}

AActor* UCTLockOnLibrary::GetAttackTarget(const AActor* Attacker)
{
    const auto* LockOn = IsValid(Attacker) ? Attacker->FindComponentByClass<UCTLockOnComponent>() : nullptr;
    AActor* Target = LockOn ? LockOn->GetLockOnTarget() : nullptr;
    if (!Target && IsValid(Attacker))
        if (auto* AI=Attacker->FindComponentByClass<UCTCombatAIComponent>()) Target=AI->GetAttackTarget();
    return IsEligibleTarget(Attacker, Target) ? Target : nullptr;
}
