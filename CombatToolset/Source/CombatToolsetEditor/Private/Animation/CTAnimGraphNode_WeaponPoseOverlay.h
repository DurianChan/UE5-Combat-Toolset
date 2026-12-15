#pragma once

#include "AnimGraphNode_Base.h"
#include "Animation/CTAnimNode_WeaponPoseOverlay.h"
#include "CTAnimGraphNode_WeaponPoseOverlay.generated.h"

UCLASS()
class UAnimGraphNode_CTWeaponPoseOverlay : public UAnimGraphNode_Base
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category=Settings)
    FAnimNode_CTWeaponPoseOverlay Node;

    virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override { return INVTEXT("CT Weapon Pose Overlay"); }
    virtual FString GetNodeCategory() const override { return TEXT("CombatToolset"); }
};
