#pragma once

#include "Engine/DeveloperSettings.h"
#include "GAEDeveloperSettings.generated.h"

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Gameplay Ability Extension"))
class GAMEPLAYABILITYEXTENSION_API UGAEDeveloperSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    UPROPERTY(Config, EditAnywhere, Category="Runtime", meta=(ClampMin="1"))
    int32 MaxTransitionsPerFrame = 8;

    UPROPERTY(Config, EditAnywhere, Category="Runtime", meta=(ClampMin="1"))
    int32 MaxEventsPerDispatch = 256;

    UPROPERTY(Config, EditAnywhere, Category="Editor")
    TArray<FString> BlueprintScanPaths;

    UPROPERTY(Config, EditAnywhere, Category="Editor")
    TArray<FSoftClassPath> AllowedActionClasses;

    UPROPERTY(Config, EditAnywhere, Category="Debug")
    bool bRecordDebugEvents = true;
};
