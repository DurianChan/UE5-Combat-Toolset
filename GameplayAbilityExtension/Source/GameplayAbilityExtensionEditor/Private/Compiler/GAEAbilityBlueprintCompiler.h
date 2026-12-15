#pragma once

#include "KismetCompiler.h"

class FGAEAbilityBlueprintCompilerContext final : public FKismetCompilerContext
{
public:
    using FKismetCompilerContext::FKismetCompilerContext;

protected:
    virtual void PostCompileDiagnostics() override;
    virtual void CopyTermDefaultsToDefaultObject(UObject* DefaultObject) override;
};
