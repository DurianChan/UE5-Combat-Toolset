#pragma once

#include "AnimNotify_PlayNiagaraEffect.h"
#include "CTAnimNotify_CombatNiagara.generated.h"

/** Play slash visuals for everyone, with camera feedback only for the local attacker. */
UCLASS(const, meta=(DisplayName="CT Combat Niagara"))
class COMBATTOOLSET_API UCTAnimNotify_CombatNiagara : public UAnimNotify_PlayNiagaraEffect
{
    GENERATED_BODY()
public:
    static bool HasShakeEmitter(const UNiagaraSystem* System);
protected:
    virtual UFXSystemComponent* SpawnEffect(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation) override;
};
