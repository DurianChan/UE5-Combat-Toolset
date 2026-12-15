#include "HitReact/CTGA_Respawn.h"
#include "HitReact/CTGA_HitReact.h"
#include "Abilities/CTAbilitySystemComponent.h"
#include "Abilities/CTCombatAttributes.h"
#include "CTGameplayTags.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/MeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace CTLife
{
double Now(UWorld* World)
{
    auto* State = World->GetGameState();
    return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

// The old pawn may already be gone when an occupied start becomes available.
void Restart(APlayerController* PC, UMaterialInterface* Material, float Duration)
{
    if (!IsValid(PC) || PC->GetPawn() || PC->IsActorBeingDestroyed()) return;
    auto* Mode = PC->GetWorld()->GetAuthGameMode();
    if (!Mode || Mode->HasMatchEnded()) return;
    Mode->RestartPlayer(PC);
    APawn* NewPawn = PC->GetPawn();
    if (!NewPawn)
    {
        FTimerHandle Retry;
        PC->GetWorldTimerManager().SetTimer(Retry, FTimerDelegate::CreateWeakLambda(PC,
            [PC, FX = TWeakObjectPtr<UMaterialInterface>(Material), Duration]()
            {
                Restart(PC, FX.Get(), Duration);
            }), .5f, false);
        return;
    }
    if (auto* Fresh = NewPawn->FindComponentByClass<UCTAbilitySystemComponent>())
    {
        using A = UCTCombatAttributes;
        Fresh->SetNumericAttributeBase(A::GetHealthAttribute(), Fresh->GetNumericAttribute(A::GetMaxHealthAttribute()));
        Fresh->SetNumericAttributeBase(A::GetPostureAttribute(), Fresh->GetNumericAttribute(A::GetMaxPostureAttribute()));
        Fresh->BeginLifeVisual(Material, 0.f, Duration, true);
    }
}

struct FSlot
{
    TWeakObjectPtr<UMeshComponent> Mesh;
    int32 Index;
    TStrongObjectPtr<UMaterialInterface> Original;
};

struct FVisual
{
    TArray<FSlot> Slots;
    TStrongObjectPtr<UMaterialInstanceDynamic> Instance;
    void Restore()
    {
        for (auto& Slot : Slots)
        {
            auto* Mesh = Slot.Mesh.Get();
            if (Mesh && Mesh->GetMaterial(Slot.Index) == Instance.Get())
                Mesh->SetMaterial(Slot.Index, Slot.Original.Get());
        }
        Slots.Reset();
    }
    ~FVisual() { Restore(); }
};
}

void UCTAbilitySystemComponent::BeginLifeVisual(UMaterialInterface* Material, float Delay, float Duration, bool bForming)
{
    if (!IsOwnerActorAuthoritative() || !GetAvatarActor()) return;
    LifeVisual.Material = Material;
    LifeVisual.Start = CTLife::Now(GetWorld()) + FMath::Max(0.f, Delay);
    LifeVisual.Duration = FMath::Max(.1f, Duration);
    LifeVisual.bForming = bForming;
    GetOwner()->ForceNetUpdate();
    if (!bForming)
        GetWorld()->GetTimerManager().SetTimer(LifeTimer, this, &ThisClass::FinishDeath,
            FMath::Max(0.f, Delay) + LifeVisual.Duration, false);
    OnRep_LifeVisual();
}

void UCTAbilitySystemComponent::OnRep_LifeVisual()
{
    auto& Timers = GetWorld()->GetTimerManager();
    Timers.ClearTimer(VisualTimer);
    ActiveVisual.Reset();
    if (GetWorld()->GetNetMode() == NM_DedicatedServer) return;
    // The original GAS montage is blending out. Hold its actual final sample in a
    // separate playback so stopping the old ability cannot release the pose.
    auto* Anim = AbilityActorInfo.IsValid() ? AbilityActorInfo->GetAnimInstance() : nullptr;
    const auto* Down = LifeVisual.DownedMontage.Get();
    if (Anim && Down && !LifeVisual.bForming && !Down->SlotAnimTracks.IsEmpty())
    {
        const auto& Slot = Down->SlotAnimTracks[0];
        const float End = FMath::Max(0.f, Down->GetPlayLength() - .001f);
        const auto* Segment = Slot.AnimTrack.GetSegmentAtTime(End);
        float Sample = 0.f;
        if (auto* Sequence = Segment ? Segment->GetAnimationData(End, Sample) : nullptr)
        {
            auto* Hold = UAnimMontage::CreateSlotAnimationAsDynamicMontage(Sequence, Slot.SlotName, 0.f, 0.f);
            if (Hold)
            {
                Hold->bEnableAutoBlendOut = false;
                Anim->Montage_Play(Hold, 1.f, EMontagePlayReturnType::MontageLength, Sample, false);
                Anim->Montage_Pause(Hold);
            }
        }
    }
    if (!LifeVisual.Material) return;
    // Timer removal can be deferred until the next tick, including during PIE teardown.
    ActiveVisual = MakeShared<CTLife::FVisual>();
    auto Update = FTimerDelegate::CreateWeakLambda(this, [this]()
    {
        auto Visual = ActiveVisual;
        if (!Visual) return;
        const float T = (CTLife::Now(GetWorld()) - LifeVisual.Start) / LifeVisual.Duration;
        auto* Body = GetOwner();
        if (T < 0.f) return;
        if (T >= 1.f && LifeVisual.bForming)
        {
            ActiveVisual.Reset();
            GetWorld()->GetTimerManager().ClearTimer(VisualTimer);
            return;
        }
        if (!Visual->Instance.IsValid())
        {
            Visual->Instance.Reset(UMaterialInstanceDynamic::Create(LifeVisual.Material, this));
            Visual->Instance->SetScalarParameterValue(TEXT("Forming"), LifeVisual.bForming ? 1.f : 0.f);
        }
        TArray<AActor*> Parts{Body};
        Body->GetAttachedActors(Parts, false, true);
        FBox Box(ForceInit);
        for (auto* Part : Parts)
        {
            for (auto* Mesh : TInlineComponentArray<UMeshComponent*>(Part))
            {
                if (!Mesh->IsVisible() || !(Mesh->IsA<USkinnedMeshComponent>() || Mesh->IsA<UStaticMeshComponent>())) continue;
                Box += Mesh->Bounds.GetBox();
                for (int32 I = 0; I < Mesh->GetNumMaterials(); ++I)
                {
                    auto* Original = Mesh->GetMaterial(I);
                    if (Original == Visual->Instance.Get()) continue;
                    Visual->Slots.Add({Mesh, I, TStrongObjectPtr<UMaterialInterface>(Original)});
                    Mesh->SetMaterial(I, Visual->Instance.Get());
                }
            }
        }
        if (Box.IsValid)
        {
            Visual->Instance->SetScalarParameterValue(TEXT("Bottom"), Box.Min.Z);
            Visual->Instance->SetScalarParameterValue(TEXT("Height"), FMath::Max(1., Box.GetSize().Z));
        }
        Visual->Instance->SetScalarParameterValue(TEXT("Progress"), FMath::Min(T, 1.f));
        if (T >= 1.f)
        {
            Visual->Slots.Reset();
            ActiveVisual.Reset();
            GetWorld()->GetTimerManager().ClearTimer(VisualTimer);
        }
    });
    Timers.SetTimer(VisualTimer, Update, 1.f/60.f, true);
    Update.ExecuteIfBound();
}

void UCTAbilitySystemComponent::GrantPlayerRespawn()
{
    auto* Pawn = Cast<APawn>(GetAvatarActor());
    if (!Pawn || !Pawn->IsPlayerControlled() || !IsOwnerActorAuthoritative()) return;
    for (const auto& Spec : GetActivatableAbilities())
    {
        auto* Death = Cast<UCTGA_Death>(Spec.Ability);
        if (!Death || !Death->PlayerRespawnAbility) continue;
        if (!FindAbilitySpecFromClass(Death->PlayerRespawnAbility))
            GiveAbility(FGameplayAbilitySpec(Death->PlayerRespawnAbility));
        return;
    }
}

void UCTAbilitySystemComponent::FinishDeath()
{
    auto* Pawn = Cast<APawn>(GetAvatarActor());
    if (!IsValid(Pawn) || !Pawn->HasAuthority() || !HasMatchingGameplayTag(CTGameplayTags::Dead)) return;
    // End the non-cancellable death ability before tearing down the avatar.
    for (const auto& Spec : GetActivatableAbilities())
    {
        if (auto* Death = Cast<UCTGA_Death>(Spec.GetPrimaryInstance()); Death && Spec.IsActive())
        {
            Death->CompleteDeath();
            break;
        }
    }
    if (Pawn->IsPlayerControlled())
    {
        for (const auto& Spec : GetActivatableAbilities())
        {
            if (Cast<UCTGA_Respawn>(Spec.Ability) && TryActivateAbility(Spec.Handle, false))
            {
                // GAS releases its ability list lock when activation returns.
                Pawn->Destroy();
                return;
            }
        }
        UE_LOG(LogTemp, Error, TEXT("Failed to activate player respawn for %s"), *GetNameSafe(Pawn));
        return;
    }
    Pawn->Destroy();
}

UCTGA_Respawn::UCTGA_Respawn()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
    NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnly;
    ActivationRequiredTags.AddTag(CTGameplayTags::Dead);
}

void UCTGA_Respawn::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData)
{
    auto* Old = Cast<APawn>(Info->AvatarActor.Get());
    auto* PC = Old ? Cast<APlayerController>(Old->GetController()) : nullptr;
    auto* Mode = GetWorld()->GetAuthGameMode();
    auto* ASC = Cast<UCTAbilitySystemComponent>(Info->AbilitySystemComponent.Get());
    const float Duration = FormDuration;
    EndAbility(Handle, Info, ActivationInfo, false, !PC || !Mode || !ASC);
    if (!PC || !Mode || !ASC) return;
    auto* Material = ASC->LifeVisual.Material.Get();
    Old->SetActorEnableCollision(false);
    PC->UnPossess();
    CTLife::Restart(PC, Material, Duration);
}
