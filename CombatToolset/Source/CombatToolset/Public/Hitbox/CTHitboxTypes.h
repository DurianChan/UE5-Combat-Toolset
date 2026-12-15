#pragma once

#include "Equipment/CTEquipmentTypes.h"
#include "Defense/CTDefenseTypes.h"
#include "GameplayEffectTypes.h"
#include "GenericTeamAgentInterface.h"
#include "Hitbox/CTHitData.h"
#include "Engine/NetSerialization.h"
#include "CTHitboxTypes.generated.h"

class UCurveFloat;
class UAnimSequenceBase;

UENUM()
enum class ECTHitSourceType : uint8 { MeleeWindow, AreaHit, AreaEffect, Projectile };

USTRUCT()
struct COMBATTOOLSET_API FCTHitReport
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<AActor> Attacker;
    UPROPERTY()
    TObjectPtr<AActor> Target;
    UPROPERTY()
    ECTHitSourceType SourceType = ECTHitSourceType::MeleeWindow;
    UPROPERTY()
    TObjectPtr<UAnimSequenceBase> Animation;
    UPROPERTY()
    TObjectPtr<AActor> SourceActor;
    UPROPERTY()
    int32 HitIndex = 0;
    UPROPERTY()
    int32 Sequence = 0;
    UPROPERTY()
    int64 SourceSerial = 0;
    UPROPERTY()
    bool bImpactArea = false;
    UPROPERTY()
    int32 Contact = 1;
    UPROPERTY()
    FVector_NetQuantize ImpactPoint = FVector::ZeroVector;
    UPROPERTY()
    FVector_NetQuantizeNormal ImpactNormal = FVector::UpVector;
    UPROPERTY()
    FName BoneName;
    UPROPERTY()
    FVector_NetQuantize SourceLocation = FVector::ZeroVector;
    UPROPERTY()
    float Falloff = 1.f;
    UPROPERTY()
    ECTDefenseResult Defense = ECTDefenseResult::None;
    UPROPERTY()
    FName CounterRow;
    UPROPERTY()
    FVector_NetQuantize DefenderLocation = FVector::ZeroVector;
    UPROPERTY()
    float DefenderYaw = 0.f;
};


UENUM(BlueprintType)
enum class ECTHitShapeType : uint8 { Sphere, Capsule, Box, Line };

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitShape
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    ECTHitShapeType Type = ECTHitShapeType::Sphere;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox", meta=(ClampMin="0.1"))
    float Radius = 8.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox", meta=(ClampMin="0"))
    float HalfHeight = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    FVector HalfExtent = FVector(5.f);

    FCollisionShape MakeCollisionShape() const;
    float GetFalloffRadius(const FVector& LocalOffset) const;
};

UENUM(BlueprintType)
enum class ECTHitMeshSource : uint8 { WeaponPart, CharacterMesh };

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTMeleeTraceDef
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(Categories="Equipment.Part,Hitbox.Body"))
    FGameplayTag HitboxTag;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    ECTHitMeshSource Source = ECTHitMeshSource::WeaponPart;
    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(Categories="Equipment.Part"))
    FGameplayTag WeaponPart;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FName StartSocket;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FVector StartOffset = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FName EndSocket;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FVector EndOffset = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(ClampMin="1", ClampMax="16"))
    int32 SampleCount = 4;
    UPROPERTY(EditAnywhere, Category="Hitbox")
    FCTHitShape Shape;
    UPROPERTY(EditAnywhere, Category="Hitbox", meta=(ClampMin="1"))
    float MaxSubstepDistance = 30.f;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitboxFragment : public FCTWeaponFragment
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Hitbox")
    TArray<FCTMeleeTraceDef> Traces;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitPolicy
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox", meta=(ClampMin="1"))
    int32 MaxHitsPerTarget = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox", meta=(ClampMin="0"))
    float RehitInterval = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox", meta=(ClampMin="0"))
    int32 MaxTargets = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    FGameplayTagRequirements TargetRequirements;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTHitPayload
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadWrite, Category="Hitbox")
    FGameplayEffectSpecHandle DamageSpec;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox", meta=(Categories="GameplayCue"))
    FGameplayTag HitCue;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    FGameplayTagContainer AttackTags;
    UPROPERTY()
    TWeakObjectPtr<UObject> SourceObject;
    UPROPERTY(BlueprintReadWrite, Category="Hitbox")
    FCTHitData HitData;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    int32 HitIndex = 0;
};

USTRUCT()
struct COMBATTOOLSET_API FCTHitPresentation
{
    GENERATED_BODY()

    UPROPERTY()
    FCTHitReactionParams Reaction;
    UPROPERTY()
    float AttackerHitStop = 0.f;
    UPROPERTY()
    float PostureDamage = 20.f;
    UPROPERTY()
    FGameplayTagContainer AttackTags;
    UPROPERTY()
    FGameplayTag HitCue;

    void SetFrom(const FCTHitPayload& Payload);
    FCTHitData MakeHitData() const;
};

UENUM(BlueprintType)
enum class ECTAreaOrigin : uint8 { Actor, Socket, TargetLocation };

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTAreaQuery
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    FCTHitShape Shape;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox", meta=(ClampMin="0", ClampMax="360"))
    float ConeAngle = 360.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    ECTAreaOrigin Origin = ECTAreaOrigin::Actor;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    FName Socket;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    FVector Offset = FVector(100.f, 0.f, 0.f);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    bool bProjectToGround = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    bool bRequireLineOfSight = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    TObjectPtr<UCurveFloat> Falloff;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Hitbox")
    FCTHitPolicy Policy;
};

struct FCTHitWindowHandle
{
    uint64 Id = 0;
    bool IsValid() const { return Id != 0; }
};

// Project default. Other projects using the plugin can override the component/actor channel.
inline constexpr ECollisionChannel CTHitboxChannel = ECC_GameTraceChannel1;
