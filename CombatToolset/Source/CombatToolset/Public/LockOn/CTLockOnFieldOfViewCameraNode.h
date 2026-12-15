#pragma once

#include "Core/CameraNode.h"
#include "Core/CameraParameters.h"
#include "CTLockOnFieldOfViewCameraNode.generated.h"

UCLASS(meta=(DisplayName="Add Field of View", CameraNodeCategories="Common,Lens"))
class COMBATTOOLSET_API UCTLockOnFieldOfViewCameraNode : public UCameraNode
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category="Lens")
    FFloatCameraParameter FieldOfViewOffset = 5.f;

protected:
    virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;
};
