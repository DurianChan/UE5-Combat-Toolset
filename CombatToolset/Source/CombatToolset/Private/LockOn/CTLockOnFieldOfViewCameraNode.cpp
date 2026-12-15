#include "LockOn/CTLockOnFieldOfViewCameraNode.h"

#include "Core/CameraEvaluationContext.h"
#include "Core/CameraParameterReader.h"

namespace UE::Cameras
{
class FCTLockOnFieldOfViewEvaluator : public FCameraNodeEvaluator
{
    UE_DECLARE_CAMERA_NODE_EVALUATOR(COMBATTOOLSET_API, FCTLockOnFieldOfViewEvaluator)

protected:
    virtual void OnInitialize(const FCameraNodeEvaluatorInitializeParams&, FCameraNodeEvaluationResult&) override
    {
        SetNodeEvaluatorFlags(ECameraNodeEvaluatorFlags::None);
        Offset.Initialize(GetCameraNodeAs<UCTLockOnFieldOfViewCameraNode>()->FieldOfViewOffset);
    }

    virtual void OnRun(const FCameraNodeEvaluationParams&, FCameraNodeEvaluationResult& Result) override
    {
        const double FOV = Result.CameraPose.GetEffectiveFieldOfView(false) + Offset.Get(Result.VariableTable);
        Result.CameraPose.SetFieldOfView(FMath::Clamp(FOV, 1.0, 179.0));
        Result.CameraPose.SetFocalLength(-1.f);
    }

private:
    TCameraParameterReader<float> Offset;
};

UE_DEFINE_CAMERA_NODE_EVALUATOR(FCTLockOnFieldOfViewEvaluator)
}

FCameraNodeEvaluatorPtr UCTLockOnFieldOfViewCameraNode::OnBuildEvaluator(
    FCameraNodeEvaluatorBuilder& Builder) const
{
    return Builder.BuildEvaluator<UE::Cameras::FCTLockOnFieldOfViewEvaluator>();
}
