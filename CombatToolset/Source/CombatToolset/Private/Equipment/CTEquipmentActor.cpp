#include "Equipment/CTEquipmentActor.h"

#include "CTEquipmentMesh.h"

ACTEquipmentActor::ACTEquipmentActor()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    SetReplicates(false);
    PrimaryActorTick.bCanEverTick = false;
}

void ACTEquipmentActor::Initialize(const FCTWeaponRow& Row, USceneComponent* AttachTarget)
{
    AttachmentTarget = AttachTarget;
    Parts = Row.Meshes;
    for (const FCTEquipmentMeshPart& Part : Parts)
    {
        if (!PartMeshes.Contains(Part.PartTag))
        {
            if (UMeshComponent* Mesh = CTCreateMeshPart(this, GetRootComponent(), Part))
            {
                PartMeshes.Add(Part.PartTag, Mesh);
            }
        }
    }
    OnEquipped();
}

void ACTEquipmentActor::ApplyState(ECTEquipState State)
{
    USceneComponent* Target = AttachmentTarget.Get();
    if (!Target)
    {
        return;
    }
    const bool bEquipped = State == ECTEquipState::Equipped || State == ECTEquipState::Unequipping;
    if (bWasEquipped.IsSet() && bWasEquipped.GetValue() == bEquipped)
    {
        return;
    }
    bWasEquipped = bEquipped;
    for (const FCTEquipmentMeshPart& Part : Parts)
    {
        UMeshComponent* Mesh = GetMeshByPart(Part.PartTag);
        if (!Mesh)
        {
            continue;
        }
        if (!bEquipped && Part.bHideAfterUnequip)
        {
            Mesh->SetVisibility(false, true);
            continue;
        }
        const FName Socket = bEquipped ? Part.EquippedSocket : Part.UnequippedSocket;
        const bool bAttach = !Socket.IsNone() && ensureMsgf(Target->DoesSocketExist(Socket),
            TEXT("Equipment socket %s is missing on %s (%s)."), *Socket.ToString(), *GetPathNameSafe(Target), *Part.PartTag.ToString());
        if (bAttach)
        {
            if (Mesh->GetAttachParent() != Target || Mesh->GetAttachSocketName() != Socket)
            {
                Mesh->AttachToComponent(Target, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Socket);
            }
            Mesh->SetRelativeTransform(bEquipped ? Part.EquippedOffset : Part.UnequippedOffset);
        }
        else
        {
            Mesh->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
        }
        Mesh->SetVisibility(bAttach, true);
    }
    if (bEquipped)
    {
        OnEquippedVisual();
    }
    else
    {
        OnUnequippedVisual();
    }
}

UMeshComponent* ACTEquipmentActor::GetMeshByPart(FGameplayTag PartTag) const
{
    return PartMeshes.FindRef(PartTag);
}
