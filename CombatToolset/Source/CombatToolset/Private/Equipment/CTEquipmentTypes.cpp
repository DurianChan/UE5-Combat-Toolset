#include "Equipment/CTEquipmentTypes.h"
#include "Animation/CTCombatAnimSet.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "CTGameplayTags.h"
#include "Combo/CTComboTypes.h"

#if WITH_EDITOR
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Hitbox/CTHitboxTypes.h"
#include "Misc/DataValidation.h"
#endif

void FCTWeaponRow::GetAssetPaths(TArray<FSoftObjectPath>& Paths) const
{
    const auto Add = [&Paths](const auto& Reference)
    {
        if (!Reference.IsNull())
        {
            Paths.AddUnique(Reference.ToSoftObjectPath());
        }
    };
    Add(Icon);
    Add(ActorClass);
    Add(PickupClass);
    Add(LinkedAnimLayer);
    for (const auto& Set : AbilitySets)
    {
        Add(Set);
    }
    for (const FCTEquipmentMeshPart& Mesh : Meshes)
    {
        Add(Mesh.StaticMesh);
        Add(Mesh.SkeletalMesh);
    }
    for (const FInstancedStruct& Fragment : Fragments)
    {
        if (const FCTComboFragment* Combo = Fragment.GetPtr<FCTComboFragment>())
        {
            Add(Combo->ComboTable);
        }
    }
}

bool FCTWeaponRow::ShouldFinishUnequipAtMontageEnd() const
{
    return UnequipAnimationTag.IsValid() && Meshes.ContainsByPredicate([](const FCTEquipmentMeshPart& Part)
    {
        return Part.bHideAfterUnequip;
    });
}

#if WITH_EDITOR
EDataValidationResult FCTWeaponRow::IsDataValid(FDataValidationContext& Context) const
{
    const auto PreviousErrors = Context.GetNumErrors();
    const bool bUnarmed = WeaponType == CTGameplayTags::WeaponUnarmed;
    if (!WeaponType.GetTagName().ToString().StartsWith(TEXT("Weapon.Type.")))
    {
        Context.AddError(INVTEXT("Weapon Type must be a child of Weapon.Type."));
    }
    if (!bUnarmed && AllowedSlots.IsEmpty())
    {
        Context.AddError(INVTEXT("A weapon must allow at least one equipment slot."));
    }
    if (bUnarmed && (bDroppable || !Meshes.IsEmpty()))
    {
        Context.AddError(INVTEXT("Unarmed must be non-droppable and have no mesh parts."));
    }
    if (DodgeMontages.DirectionalTags.Contains(ECTDodgeDirection::None))
    {
        Context.AddWarning(INVTEXT("The None key is not used in Directional Montages. Set No Input Montage instead."));
    }
    if (bUnarmed)
    {
        for (int32 Index = static_cast<int32>(ECTDodgeDirection::None); Index <= static_cast<int32>(ECTDodgeDirection::FL); ++Index)
        {
            if (!DodgeMontages.FindTag(static_cast<ECTDodgeDirection>(Index)))
            {
                Context.AddWarning(FText::Format(INVTEXT("Missing fallback dodge montage: {0}."),
                    StaticEnum<ECTDodgeDirection>()->GetDisplayNameTextByValue(Index)));
            }
        }
    }

    if (bUnarmed || HitReaction.IsConfigured())
    {
        HitReaction.Validate(Context);
    }

    TSet<FGameplayTag> Parts;
    for (const FCTEquipmentMeshPart& Mesh : Meshes)
    {
        if (!Mesh.PartTag.IsValid() || Parts.Contains(Mesh.PartTag))
        {
            Context.AddError(FText::Format(INVTEXT("Missing or repeated equipment part tag: {0}."), FText::FromString(Mesh.PartTag.ToString())));
        }
        Parts.Add(Mesh.PartTag);
        if (Mesh.StaticMesh.IsNull() == Mesh.SkeletalMesh.IsNull())
        {
            Context.AddError(FText::Format(INVTEXT("Part {0} requires exactly one static or skeletal mesh."),
                FText::FromString(Mesh.PartTag.ToString())));
        }
    }
    TSet<FGameplayTag> HitboxTags;
    int32 PoseFragments = 0;
    for (const FInstancedStruct& Fragment : Fragments)
    {
        const UScriptStruct* Struct = Fragment.GetScriptStruct();
        if (!Struct || Struct == FCTWeaponFragment::StaticStruct() || !Struct->IsChildOf(FCTWeaponFragment::StaticStruct()))
        {
            Context.AddError(INVTEXT("Each fragment must use a struct derived from CTWeaponFragment."));
        }
        if (const auto* Hitbox = Fragment.GetPtr<FCTHitboxFragment>())
        {
            for (const auto& Trace : Hitbox->Traces)
            {
                const FText Tag = FText::FromName(Trace.HitboxTag.GetTagName());
                if (!Trace.HitboxTag.IsValid() || HitboxTags.Contains(Trace.HitboxTag))
                {
                    Context.AddError(FText::Format(INVTEXT("Missing or repeated hitbox tag: {0}."), Tag));
                }
                HitboxTags.Add(Trace.HitboxTag);
                if (Trace.SampleCount < 1 || Trace.SampleCount > 16)
                {
                    Context.AddError(FText::Format(INVTEXT("{0}: Sample Count must be between 1 and 16."), Tag));
                }
                if (Trace.StartSocket == Trace.EndSocket && Trace.StartOffset.Equals(Trace.EndOffset))
                {
                    Context.AddError(FText::Format(INVTEXT("{0}: Hitbox endpoints must differ."), Tag));
                }
                if (Trace.Source != ECTHitMeshSource::WeaponPart)
                {
                    continue; // Character sockets depend on the pawn that equips the row.
                }
                const auto* Part = Meshes.FindByPredicate([&](const auto& Mesh) { return Mesh.PartTag == Trace.WeaponPart; });
                if (!Part)
                {
                    Context.AddError(FText::Format(INVTEXT("{0}: Hitbox refers to a missing weapon part."), Tag));
                    continue;
                }
                const auto* Static = Part->StaticMesh.LoadSynchronous();
                const auto* Skeletal = Part->SkeletalMesh.LoadSynchronous();
                for (FName Socket : {Trace.StartSocket, Trace.EndSocket})
                {
                    if (!Socket.IsNone() && !(Static && Static->FindSocket(Socket)) &&
                        !(Skeletal && (Skeletal->FindSocket(Socket) || Skeletal->GetRefSkeleton().FindBoneIndex(Socket) != INDEX_NONE)))
                    {
                        Context.AddError(FText::Format(INVTEXT("{0}: Mesh is missing hitbox socket or bone {1}."),
                            Tag, FText::FromName(Socket)));
                    }
                }
            }
        }
        if (const auto* Pose = Fragment.GetPtr<FCTWeaponPoseFragment>())
        {
            if (++PoseFragments > 1)
            {
                Context.AddError(INVTEXT("A weapon can have only one CT Weapon Pose fragment."));
            }
            const UAnimSequence* Sequence = UCTCombatAnimSet::Authored<UAnimSequence>(Pose->UpperBodyPoseTag);
            if (!Sequence || Pose->BoneWeights.IsEmpty())
            {
                Context.AddWarning(INVTEXT("CT Weapon Pose requires an animation and at least one bone weight."));
            }
            if (const USkeleton* Skeleton = Sequence ? Sequence->GetSkeleton() : nullptr)
            {
                for (const FCTPoseBoneWeight& Bone : Pose->BoneWeights)
                {
                    if (Skeleton->GetReferenceSkeleton().FindBoneIndex(Bone.Bone) == INDEX_NONE)
                    {
                        Context.AddWarning(FText::Format(INVTEXT("Weapon pose animation has no bone named {0}."), FText::FromName(Bone.Bone)));
                    }
                }
            }
        }
    }
    return Context.GetNumErrors() > PreviousErrors ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}

void FCTWeaponRow::OnDataTableChanged(const UDataTable* DataTable, FName RowName)
{
    FDataValidationContext Context;
    IsDataValid(Context);
    for (const auto& Issue : Context.GetIssues())
    {
        UE_LOG(LogDataTable, Warning, TEXT("%s [%s]: %s"), *GetPathNameSafe(DataTable), *RowName.ToString(), *Issue.Message.ToString());
    }
}
#endif
