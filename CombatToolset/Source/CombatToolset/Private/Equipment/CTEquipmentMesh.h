#pragma once

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Equipment/CTEquipmentTypes.h"

inline UMeshComponent* CTCreateMeshPart(AActor* Owner, USceneComponent* Parent, const FCTEquipmentMeshPart& Part)
{
    UMeshComponent* Component = nullptr;
    if (UStaticMesh* Mesh = Part.StaticMesh.Get())
    {
        UStaticMeshComponent* Static = NewObject<UStaticMeshComponent>(Owner);
        Static->SetStaticMesh(Mesh);
        Component = Static;
    }
    else if (USkeletalMesh* SkeletalAsset = Part.SkeletalMesh.Get())
    {
        USkeletalMeshComponent* Skeletal = NewObject<USkeletalMeshComponent>(Owner);
        Skeletal->SetSkeletalMeshAsset(SkeletalAsset);
        Component = Skeletal;
    }
    if (Component)
    {
        Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Component->SetGenerateOverlapEvents(false);
        Component->SetupAttachment(Parent);
        Owner->AddInstanceComponent(Component);
        Component->RegisterComponent();
    }
    return Component;
}
