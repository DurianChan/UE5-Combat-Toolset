#include "Combo/CTComboTypes.h"
#include "CTAssetPaths.h"
#include "Animation/CTCombatAnimSet.h"
#include "Abilities/CTGameplayEffectValidation.h"

#include "CTGameplayTags.h"

#if WITH_EDITOR
#include "Animation/AnimMontage.h"
#include "Combo/CTAnimNotifyState_ComboWindow.h"
#include "GameplayEffect.h"
#include "Hitbox/CTAnimNotifies_Hitbox.h"
#include "HitReact/CTAnimNotifies_HitReact.h"
#include "Equipment/CTEquipmentTypes.h"
#include "Misc/DataValidation.h"
#endif

FCTHitData FCTAttackData::ToHitData() const
{
    FCTHitData Hit;
    Hit.DamageMultiplier = DamageMultiplier;
    Hit.Reaction.Strength = HitStrength;
    Hit.Reaction.KnockbackDistance = KnockbackDistance;
    Hit.Reaction.VictimHitStop = HitStopSeconds;
    Hit.AttackerHitStop = HitStopSeconds;
    Hit.AttackTags = AttackTags;
    Hit.HitCue = HitCue;
    Hit.DamageEffect = DamageEffect;
    Hit.SetByCaller = SetByCaller;
    return Hit;
}

FCTHitData FCTAttackRow::ComposeHit(int32 HitIndex) const
{
    FCTHitData Hit = DefaultHit;
#if WITH_EDITOR
    if (HasLegacyHitData() && DefaultHit == FCTHitData{})
    {
        Hit = (Hits.IsValidIndex(HitIndex) ? Hits[HitIndex] : Attack).ToHitData();
    }
#endif
    if (const FCTHitOverride* Override = HitOverrides.FindByPredicate(
        [HitIndex](const FCTHitOverride& Entry) { return Entry.HitIndex == HitIndex; }))
    {
        Override->Apply(Hit);
    }
    return Hit;
}

#if WITH_EDITOR
bool FCTAttackRow::HasLegacyHitData() const
{
    return !Hits.IsEmpty() || !(Attack.ToHitData() == FCTHitData{}) ||
        Attack.WarpDistance != 0.f || Attack.PoiseDamage != 0.f;
}
#endif

FGameplayTag CTComboWindowEvent(ECTComboWindow Type, bool bBegin)
{
    using namespace CTGameplayTags;
    switch (Type)
    {
    case ECTComboWindow::Cancel: return bBegin ? CancelBegin : CancelEnd;
    case ECTComboWindow::HitDetection: return bBegin ? HitDetectionBegin : HitDetectionEnd;
    case ECTComboWindow::InputBuffer: return bBegin ? InputBufferBegin : InputBufferEnd;
    case ECTComboWindow::Combo: return bBegin ? ComboBegin : ComboEnd;
    case ECTComboWindow::Recovery: return bBegin ? RecoveryBegin : RecoveryEnd;
    default: return {};
    }
}

FName FCTAttackRow::ResolveEntry(const UDataTable& Table, FGameplayTag Input, const FGameplayTagContainer& Tags)
{
    FName Best;
    int32 Priority = MIN_int32;
    Table.ForeachRow<FCTAttackRow>(TEXT("Combo entry"), [&](const FName& Name, const FCTAttackRow& Row)
    {
        if (Row.EntryInputs.HasTagExact(Input) && Row.EntryRequirements.RequirementsMet(Tags) &&
            (Best.IsNone() || Row.EntryPriority > Priority || (Row.EntryPriority == Priority && Name.LexicalLess(Best))))
        {
            Priority = Row.EntryPriority;
            Best = Name;
        }
    });
    return Best;
}

FName FCTAttackRow::ResolveNext(const UDataTable& Table, FName From, FGameplayTag Input, const FGameplayTagContainer& Tags)
{
    if (const auto* Row = Table.FindRow<FCTAttackRow>(From, TEXT("Combo edge"), false))
    {
        for (const FCTComboEdge& Edge : Row->Next)
        {
            if (Edge.InputTag == Input && Edge.Requirements.RequirementsMet(Tags) && Table.GetRowMap().Contains(Edge.NextRow))
            {
                return Edge.NextRow;
            }
        }
    }
    return NAME_None;
}

#if WITH_EDITOR
EDataValidationResult FCTAttackRow::IsDataValid(FDataValidationContext& Context) const
{
    const auto Before = Context.GetNumErrors();
    CTGameplayEffectValidation::Check(ComposeHit(INDEX_NONE).DamageEffect, INVTEXT("DefaultHit.DamageEffect"), Context);
    CTGameplayEffectValidation::CheckScopedArmor(ArmorEffect, INVTEXT("ArmorEffect"), Context);
    const auto CheckStrength = [&Context](FGameplayTag Tag)
    {
        if (!Tag.IsValid())
        {
            return;
        }
        const auto* Weapons = LoadObject<UDataTable>(nullptr,
            *CTAssetPaths::Resolve(TEXT("DT_WeaponState.DT_WeaponState")), nullptr, LOAD_NoWarn);
        if (!Weapons || Weapons->GetRowStruct() != FCTWeaponRow::StaticStruct())
        {
            return;
        }
        bool bMapped = false;
        Weapons->ForeachRow<FCTWeaponRow>(TEXT("Validate hit strength"), [&](FName, const FCTWeaponRow& Row)
        {
            bMapped |= Row.HitReaction.StrengthToLevel.Contains(Tag);
        });
        if (!bMapped)
        {
            Context.AddWarning(FText::Format(INVTEXT("{0} is missing from the DT_WeaponState hit reaction strength maps."),
                FText::FromName(Tag.GetTagName())));
        }
    };
    CheckStrength(ComposeHit(INDEX_NONE).Reaction.Strength);
    TSet<int32> OverrideIndices;
    for (const FCTHitOverride& Override : HitOverrides)
    {
        if (Override.HitIndex < 0 || OverrideIndices.Contains(Override.HitIndex))
        {
            Context.AddError(FText::Format(INVTEXT("Invalid or duplicate hit override index {0}."),
                FText::AsNumber(Override.HitIndex)));
        }
        OverrideIndices.Add(Override.HitIndex);
        if (Override.bOverrideReaction)
        {
            CheckStrength(Override.Reaction.Strength);
        }
        CTGameplayEffectValidation::Check(Override.DamageEffect,
            FText::Format(INVTEXT("Hit override {0}: DamageEffect"), FText::AsNumber(Override.HitIndex)), Context);
    }
    if (!AnimationTag.IsValid())
    {
        Context.AddError(INVTEXT("Attack montage is required."));
    }
    else if (const auto* Asset = UCTCombatAnimSet::Authored<UAnimMontage>(AnimationTag))
    {
        float ReleaseTime = 0.f;
        if (IsCharged())
        {
            const int32 Start = Asset->GetSectionIndex(StartSection);
            const int32 Hold = Asset->GetSectionIndex(ChargeHoldSection);
            const int32 Release = Asset->GetSectionIndex(ChargeReleaseSection);
            if (Start == INDEX_NONE || Hold <= Start || Release <= Hold ||
                Asset->CompositeSections[Start].NextSectionName != ChargeHoldSection ||
                Asset->CompositeSections[Hold].NextSectionName != ChargeHoldSection)
            {
                Context.AddError(INVTEXT("Charged attacks require ordered start, looping hold and release sections."));
            }
            else
            {
                ReleaseTime = Asset->CompositeSections[Release].GetTime();
            }
        }
        TSet<int32> WindowIndices;
        for (const auto& Event : Asset->Notifies)
        {
            const auto* Legacy = Cast<UCTAnimNotifyState_ComboWindow>(Event.NotifyStateClass);
            if (Legacy && Legacy->WindowType == ECTComboWindow::HitDetection)
            {
                Context.AddWarning(INVTEXT("Legacy HitDetection window: migrate to CT Hit Window."));
            }
            if (const auto* ArmorWindow = Cast<UCTAnimNotifyState_ArmorWindow>(Event.NotifyStateClass))
            {
                CTGameplayEffectValidation::CheckScopedArmor(ArmorWindow->ArmorEffect, INVTEXT("CT Armor Window"), Context);
            }
            const auto* Window = Cast<UCTAnimNotifyState_HitWindow>(Event.NotifyStateClass);
            const auto* Area = Cast<UCTAnimNotify_AreaHit>(Event.Notify);
            const int32 Index = Window ? Window->HitIndex : (Area ? Area->HitIndex : 0);
            if (Window || Area)
            {
                WindowIndices.Add(Index);
                if (Event.GetTime() < ReleaseTime)
                {
                    Context.AddError(INVTEXT("Charged attack hit notifications must start in the release section."));
                }
            }
            if ((Window || Area) && Index < 0)
            {
                Context.AddWarning(FText::Format(INVTEXT("Hit Index {0} must be nonnegative."),
                    FText::AsNumber(Index)));
            }
        }
        for (int32 Index : OverrideIndices)
        {
            if (!WindowIndices.Contains(Index))
            {
                Context.AddWarning(FText::Format(INVTEXT("Hit override {0} has no matching hit notification."),
                    FText::AsNumber(Index)));
            }
        }
    }
    if (!FMath::IsFinite(PlayRate) || PlayRate <= 0.f)
    {
        Context.AddError(INVTEXT("Attack play rate must be positive and finite."));
    }
    for (int32 Index = 0; Index < Next.Num(); ++Index)
    {
        const FCTComboEdge& Edge = Next[Index];
        if (!Edge.InputTag.IsValid() || Edge.NextRow.IsNone())
        {
            Context.AddError(INVTEXT("Every combo edge requires an input tag and a destination row."));
        }
        for (int32 Earlier = 0; Earlier < Index; ++Earlier)
        {
            if (Next[Earlier].InputTag == Edge.InputTag && Next[Earlier].Requirements == Edge.Requirements)
            {
                Context.AddError(FText::Format(INVTEXT("Duplicate edge for {0} with identical requirements."), FText::FromName(Edge.InputTag.GetTagName())));
                break;
            }
        }
    }
    return Context.GetNumErrors() > Before ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}

EDataValidationResult FCTAttackRow::ValidateGraph(const UDataTable& Table, FDataValidationContext& Context)
{
    const auto Before = Context.GetNumErrors();
    TArray<FName> Reachable;
    TMap<FGameplayTag, const FCTAttackRow*> MontageRows;
    Table.ForeachRow<FCTAttackRow>(TEXT("Validate combo"), [&](const FName& Name, const FCTAttackRow& Row)
    {
        if (Row.AnimationTag.IsValid())
        {
            const auto Path = Row.AnimationTag;
            if (const auto* Other = MontageRows.FindRef(Path))
            {
                TSet<int32> Indices{INDEX_NONE};
                for (const auto* Candidate : {Other, &Row})
                {
                    for (const auto& Override : Candidate->HitOverrides)
                    {
                        Indices.Add(Override.HitIndex);
                    }
                }
                for (int32 Index : Indices)
                {
                    if (!(Row.ComposeHit(Index) == Other->ComposeHit(Index)))
                    {
                        Context.AddError(FText::Format(INVTEXT("Combo row {0} shares a montage with a row that has different hit data."),
                            FText::FromName(Name)));
                        break;
                    }
                }
            }
            else
            {
                MontageRows.Add(Path, &Row);
            }
        }
        if (!Row.EntryInputs.IsEmpty())
        {
            Reachable.Add(Name);
        }
        for (const FCTComboEdge& Edge : Row.Next)
        {
            if (!Table.GetRowMap().Contains(Edge.NextRow))
            {
                Context.AddError(FText::Format(INVTEXT("Combo row {0} refers to missing destination {1}."),
                    FText::FromName(Name), FText::FromName(Edge.NextRow)));
            }
        }
    });
    if (Reachable.IsEmpty())
    {
        Context.AddError(INVTEXT("Combo table must have at least one entry row."));
    }
    TSet<FName> Visited(Reachable);
    for (int32 Index = 0; Index < Reachable.Num(); ++Index)
    {
        const auto* Row = Table.FindRow<FCTAttackRow>(Reachable[Index], TEXT("Validate combo reachability"), false);
        for (const FCTComboEdge& Edge : Row->Next)
        {
            if (Table.GetRowMap().Contains(Edge.NextRow) && !Visited.Contains(Edge.NextRow))
            {
                Visited.Add(Edge.NextRow);
                Reachable.Add(Edge.NextRow);
            }
        }
    }
    for (FName Name : Table.GetRowNames())
    {
        if (!Visited.Contains(Name))
        {
            Context.AddWarning(FText::Format(INVTEXT("Combo row {0} cannot be reached from an entry."), FText::FromName(Name)));
        }
    }
    return Context.GetNumErrors() > Before ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}

void FCTAttackRow::OnDataTableChanged(const UDataTable* Table, FName RowName)
{
    FDataValidationContext Context;
    IsDataValid(Context);
    if (Table && Table->GetRowMap().CreateConstIterator() && Table->GetRowMap().CreateConstIterator().Key() == RowName)
    {
        ValidateGraph(*Table, Context);
    }
    for (const auto& Issue : Context.GetIssues())
    {
        UE_LOG(LogDataTable, Warning, TEXT("%s [%s]: %s"), *GetPathNameSafe(Table), *RowName.ToString(), *Issue.Message.ToString());
    }
}
#endif
