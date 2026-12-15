#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "Equipment/CTEquipmentTypes.h"
#include "CTAnimNotify_Equipment.generated.h"

UCLASS(meta=(DisplayName="CT Equipment Attach"))
class COMBATTOOLSET_API UCTAnimNotify_EquipmentAttach : public UAnimNotify
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Equipment")
    ECTEquipState Attachment = ECTEquipState::Equipped;

    virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& EventReference) override;
};
