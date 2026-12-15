#include "Hitbox/CTAction_SpawnProjectile.h"

#include "Ability/GAEGameplayAbility.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Equipment/CTEquipmentActor.h"
#include "Equipment/CTEquipmentComponent.h"
#include "Hitbox/CTHitPayloadProvider.h"
#include "Hitbox/CTHitboxQuery.h"
#include "Hitbox/CTProjectile.h"

UCTAction_SpawnProjectile::UCTAction_SpawnProjectile()
{
    bRunOnClient = true;
}

void UCTAction_SpawnProjectile::OnEnter_Implementation(const FGAEExecutionContext& Context)
{
    AActor* Avatar = Context.Avatar;
    const auto* Info = Context.GetActorInfo();
    const auto* Provider = Cast<ICTHitPayloadProvider>(Context.Ability);
    FCTHitPayload Payload;
    const bool bServer = CTHitboxQuery::IsServer(Avatar);
    if (!bServer && UCTHitLibrary::IsHostOnly())
    {
        FinishAction(EGAEResult::Succeeded);
        return;
    }
    if (!Info || !Provider || (bServer ? !Provider->MakeHitPayload(*Info, HitIndex, Payload) :
        !Info->IsLocallyControlled() || !Provider->MakeHitData(*Info, HitIndex, Payload.HitData)))
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    UMeshComponent* Mesh = CTHitboxQuery::FindMesh(Avatar);
    if (WeaponPart.IsValid())
    {
        const auto* Equipment = UCTEquipmentComponent::FindEquipment(Avatar);
        const auto* Weapon = Equipment ? Equipment->GetActiveWeaponActor() : nullptr;
        Mesh = Weapon ? Weapon->GetMeshByPart(WeaponPart) : nullptr;
    }
    if ((!Socket.IsNone() && (!Mesh || !Mesh->DoesSocketExist(Socket))) || (WeaponPart.IsValid() && !Mesh))
    {
        FinishAction(EGAEResult::Failed);
        return;
    }
    const FTransform Origin = Mesh && (!Socket.IsNone() || WeaponPart.IsValid())
        ? Mesh->GetSocketTransform(Socket) : Avatar->GetActorTransform();
    Payload.HitIndex = HitIndex;
    const FTransform Spawn(Avatar->GetActorQuat(), Origin.TransformPositionNoScale(Offset));
    if (!bServer)
    {
        Payload.HitCue = Payload.HitData.HitCue;
        Payload.AttackTags = Payload.HitData.AttackTags;
    }
    const auto* Projectile = bServer ? ACTProjectile::SpawnReplicatedCounterpart(Avatar, ProjectileClass, Spawn, Payload, Policy) :
        ACTProjectile::SpawnPredictedProjectile(Avatar, ProjectileClass, Spawn, Payload, Policy);
    FinishAction(Projectile ? EGAEResult::Succeeded : EGAEResult::Failed);
}
