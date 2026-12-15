#pragma once

#include "CoreMinimal.h"
#include "Misc/ConfigCacheIni.h"

namespace CTAssetPaths
{
inline FString Resolve(const TCHAR* RelativePath)
{
    FString Root;
    if (!GConfig || !GConfig->GetString(TEXT("CombatToolset"), TEXT("AssetRoot"), Root, GGameIni) || Root.IsEmpty())
    {
        Root = TEXT("/Game/CombatToolset");
    }
    return Root / RelativePath;
}
}
