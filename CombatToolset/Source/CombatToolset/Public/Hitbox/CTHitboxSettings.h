#pragma once

#include "Engine/DeveloperSettings.h"
#include "CTHitboxSettings.generated.h"

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Combat Toolset Hitbox"))
class COMBATTOOLSET_API UCTHitboxSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UPROPERTY(Config, EditAnywhere, Category="Reports", meta=(ClampMin="0"))
    float ReportGrace = 0.5f;

    UPROPERTY(Config, EditAnywhere, Category="Reports", meta=(ClampMin="0"))
    float MaxReportDistance = 800.f;

    UPROPERTY(Config, EditAnywhere, Category="Reports", meta=(ClampMin="1", ClampMax="32"))
    int32 MaxReportsPerRPC = 32;

    UPROPERTY(Config, EditAnywhere, Category="Defense", meta=(ClampMin="0", ClampMax="180"))
    float GuardHalfAngle = 60.f;

    UPROPERTY(Config, EditAnywhere, Category="Defense", meta=(ClampMin="0"))
    float PerfectBlockPostureMultiplier = 1.f;
};
