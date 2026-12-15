#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "CTLockOnLibrary.generated.h"

struct COMBATTOOLSET_API FCTLockOnPoint
{
    USceneComponent* Component = nullptr;
    FName Socket;
    FVector Offset = FVector::ZeroVector;

    FVector GetLocation() const;
};

UCLASS()
class COMBATTOOLSET_API UCTLockOnLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    static bool IsEligibleTarget(const AActor* Owner, AActor* Target, bool bRetainCounterTarget = false);
    static FCTLockOnPoint ResolvePoint(AActor* Target, FName DefaultSocket);
    static double ScoreTarget(double Angle, double Distance, double MaxAngle, double MaxDistance,
        double AngleWeight, double DistanceWeight);
    static double ScoreSwitch(FVector2D Current, FVector2D Candidate, int32 Direction);

    UFUNCTION(BlueprintPure, Category="Lock On")
    static AActor* GetAttackTarget(const AActor* Attacker);
};
