#include "Combo/CTAnimNotify_CombatNiagara.h"
#include "Camera/CameraShakeSourceComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Defense/CTDefenseActions.h"
#include "GameFramework/PlayerController.h"
#include "NiagaraComponent.h"
#include "NiagaraComponentRendererProperties.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
const UCameraShakeSourceComponent* FindShakeSource(const FNiagaraEmitterHandle& Handle)
{
    const UCameraShakeSourceComponent* Source = nullptr;
    if (Handle.GetIsEnabled())
    {
        Handle.ForEachEnabledRendererWithIndex([&Source](const UNiagaraRendererProperties* Renderer, int32)
        {
            const auto* Component = Cast<UNiagaraComponentRendererProperties>(Renderer);
            if (Component && !Source) Source = Cast<UCameraShakeSourceComponent>(Component->TemplateComponent);
        });
    }
    return Source;
}
}

bool UCTAnimNotify_CombatNiagara::HasShakeEmitter(const UNiagaraSystem* System)
{
    return System && System->GetEmitterHandles().ContainsByPredicate(
        [](const FNiagaraEmitterHandle& Handle){ return FindShakeSource(Handle) != nullptr; });
}

UFXSystemComponent* UCTAnimNotify_CombatNiagara::SpawnEffect(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation)
{
    if (!Mesh || !Template || Template->IsLooping()) return nullptr;
    // Disable the world-space shake source before the first particle tick. Never
    // change the shared system asset, even if several combatants use it at once.
    UNiagaraComponent* FX = nullptr;
    if (Attached)
    {
        FX = UNiagaraFunctionLibrary::SpawnSystemAttached(Template, Mesh, SocketName,
            LocationOffset, RotationOffset, EAttachLocation::KeepRelativeOffset, true, false);
    }
    else
    {
        const FTransform Socket = Mesh->GetSocketTransform(SocketName);
        FX = UNiagaraFunctionLibrary::SpawnSystemAtLocation(Mesh, Template, Socket.TransformPosition(LocationOffset),
            (Socket.GetRotation()*RotationOffset.Quaternion()).Rotator(), Scale, true, false);
    }
    if (!FX) return nullptr;
    FX->SetUsingAbsoluteScale(bAbsoluteScale);
    FX->SetRelativeScale3D(Scale);
    auto* PC = UCTCounterCameraModifier::LocalAttacker(Mesh->GetOwner());
    for (const auto& Handle : Template->GetEmitterHandles())
    {
        if (const auto* Source = FindShakeSource(Handle))
        {
            FX->SetEmitterEnable(Handle.GetName(), false);
            if (PC && Source->bAutoStart && Source->CameraShake)
                PC->PlayerCameraManager->StartCameraShake(Source->CameraShake);
        }
    }
    FX->Activate();
    return FX;
}
