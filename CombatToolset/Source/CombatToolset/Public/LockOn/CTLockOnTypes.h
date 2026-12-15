#pragma once

#include "CoreMinimal.h"
#include "CTLockOnTypes.generated.h"

UENUM(BlueprintType)
enum class ECTLockOnEndReason : uint8
{
    Manual,
    OutOfRange,
    LostSight,
    TargetLost,
    OwnerDead,
    Cleanup,
    CounterVictim
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCTLockOnTargetChanged, AActor*, NewTarget, AActor*, OldTarget);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCTLockOnEnded, ECTLockOnEndReason, Reason);
