#include "Equipment/CTWeaponPickup.h"

#include "Components/SphereComponent.h"
#include "CTEquipmentMesh.h"
#include "Engine/AssetManager.h"
#include "Equipment/CTEquipmentComponent.h"
#include "Net/UnrealNetwork.h"

ACTWeaponPickup::ACTWeaponPickup()
{
    bReplicates = true;
    SetReplicateMovement(true);
    PhysicsRoot = CreateDefaultSubobject<USphereComponent>(TEXT("PhysicsRoot"));
    PhysicsRoot->InitSphereRadius(16.f);
    PhysicsRoot->SetCollisionProfileName(TEXT("PhysicsActor"));
    PhysicsRoot->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
    SetRootComponent(PhysicsRoot);
}

void ACTWeaponPickup::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ACTWeaponPickup, Data);
}

void ACTWeaponPickup::Initialize(UDataTable* Table, FName RowName)
{
    check(HasAuthority());
    Data.Table = Table;
    Data.RowName = RowName;
    if (HasActorBegunPlay())
    {
        OnRep_Data();
    }
}

void ACTWeaponPickup::BeginPlay()
{
    Super::BeginPlay();
    OnRep_Data();
}

void ACTWeaponPickup::EndPlay(const EEndPlayReason::Type Reason)
{
    if (LoadHandle)
    {
        LoadHandle->CancelHandle();
    }
    Super::EndPlay(Reason);
}

void ACTWeaponPickup::OnRep_Data()
{
    if (LoadHandle)
    {
        LoadHandle->CancelHandle();
        LoadHandle.Reset();
    }
    for (UMeshComponent* Mesh : Meshes)
    {
        Mesh->DestroyComponent();
    }
    Meshes.Reset();

    const FCTWeaponRow* Row = Data.Table ? Data.Table->FindRow<FCTWeaponRow>(Data.RowName, TEXT("Pickup"), false) : nullptr;
    if (!Row)
    {
        return;
    }
    TArray<FSoftObjectPath> Paths;
    for (const FCTEquipmentMeshPart& Part : Row->Meshes)
    {
        if (!Part.StaticMesh.IsNull())
        {
            Paths.AddUnique(Part.StaticMesh.ToSoftObjectPath());
        }
        if (!Part.SkeletalMesh.IsNull())
        {
            Paths.AddUnique(Part.SkeletalMesh.ToSoftObjectPath());
        }
    }
    if (Paths.ContainsByPredicate([](const FSoftObjectPath& Path) { return Path.ResolveObject() == nullptr; }))
    {
        LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths,
            FStreamableDelegate::CreateUObject(this, &ThisClass::RefreshMeshes));
    }
    else
    {
        RefreshMeshes();
    }
}

void ACTWeaponPickup::RefreshMeshes()
{
    const FCTWeaponRow* Row = Data.Table ? Data.Table->FindRow<FCTWeaponRow>(Data.RowName, TEXT("Pickup"), false) : nullptr;
    if (!Row)
    {
        return;
    }
    const FCTEquipmentMeshPart* ReferencePart = Row->Meshes.FindByPredicate([](const FCTEquipmentMeshPart& Part)
    {
        return !Part.bHideAfterUnequip || !Part.UnequippedSocket.IsNone();
    });
    const FName MainSocket = ReferencePart ? ReferencePart->UnequippedSocket : NAME_None;
    for (const FCTEquipmentMeshPart& Part : Row->Meshes)
    {
        if (UMeshComponent* Mesh = CTCreateMeshPart(this, PhysicsRoot, Part))
        {
            // A part hidden on the character can still use its stored offset on the dropped pickup.
            const bool bUsePickupPose = Part.UnequippedSocket == MainSocket || (Part.bHideAfterUnequip && Part.UnequippedSocket.IsNone());
            Mesh->SetRelativeTransform(bUsePickupPose ? Part.UnequippedOffset : FTransform::Identity);
            Meshes.Add(Mesh);
        }
    }
}

void ACTWeaponPickup::ApplyDropImpulse(FVector Impulse)
{
    if (HasAuthority())
    {
        PhysicsRoot->SetSimulatePhysics(true);
        PhysicsRoot->AddImpulse(Impulse, NAME_None, true);
    }
}

bool ACTWeaponPickup::Claim()
{
    if (!HasAuthority() || bClaimed || IsActorBeingDestroyed())
    {
        return false;
    }
    bClaimed = true;
    return true;
}

bool ACTWeaponPickup::Interact_Implementation(AActor* Interactor)
{
    UCTEquipmentComponent* Equipment = UCTEquipmentComponent::FindEquipment(Interactor);
    return HasAuthority() && Equipment && Equipment->PickupWeapon(this);
}
