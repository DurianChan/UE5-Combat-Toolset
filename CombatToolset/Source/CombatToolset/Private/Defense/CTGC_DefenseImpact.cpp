#include "Defense/CTGC_DefenseImpact.h"

#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

bool UCTGC_DefenseImpact::OnExecute_Implementation(AActor* Target, const FGameplayCueParameters& Parameters) const
{
    if (!IsValid(Target) || Target->GetNetMode() == NM_DedicatedServer)
    {
        return false;
    }
    if (Sparks)
    {
        UNiagaraFunctionLibrary::SpawnSystemAtLocation(Target, Sparks, Parameters.Location,
            Parameters.Normal.IsNearlyZero() ? Target->GetActorRotation() : Parameters.Normal.Rotation(), FVector(SparkScale));
    }
    if (ImpactSound)
    {
        UGameplayStatics::PlaySoundAtLocation(Target, ImpactSound, Parameters.Location);
    }
    return Sparks || ImpactSound;
}
