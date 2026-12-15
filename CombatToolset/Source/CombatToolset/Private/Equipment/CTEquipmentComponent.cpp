#include "Equipment/CTEquipmentComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "CTGameplayTags.h"
#include "Combo/CTComboTypes.h"
#include "Engine/AssetManager.h"
#include "Engine/World.h"
#include "Equipment/CTEquipmentActor.h"
#include "Equipment/CTWeaponPickup.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

#if WITH_EDITOR
#include "Animation/CTCombatAnimSet.h"
#include "Animation/AnimMontage.h"
#include "AnimNotify_PlayNiagaraEffect.h"
#include "AnimNotifyState_TimedNiagaraEffect.h"
#include "NiagaraSystem.h"
#include "Misc/DataValidation.h"
#endif

namespace
{
FGameplayTag GetStateTag(ECTEquipState State)
{
    using namespace CTGameplayTags;
    switch (State)
    {
        case ECTEquipState::Equipping: return StateEquipping;
        case ECTEquipState::Equipped: return StateEquipped;
        case ECTEquipState::Unequipping: return StateUnequipping;
        default: return StateUnequipped;
    }
}

FGameplayTag GetActiveSlotTag(FGameplayTag Slot)
{
    FString Suffix = Slot.ToString();
    return Suffix.RemoveFromStart(TEXT("Equipment.Slot."))
        ? FGameplayTag::RequestGameplayTag(FName(TEXT("Equipment.Slot.Active.") + Suffix), false)
        : FGameplayTag();
}
}

UCTEquipmentComponent::UCTEquipmentComponent()
{
    SetIsReplicatedByDefault(true);
    DefaultActorClass = ACTEquipmentActor::StaticClass();
}

void UCTEquipmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UCTEquipmentComponent, Equipment);
    DOREPLIFETIME(UCTEquipmentComponent, Selection);
}

void FCTEquipmentList::PostReplicatedReceive(const FPostReplicatedReceiveParameters&)
{
    if (Owner)
    {
        Owner->Refresh();
    }
}

void UCTEquipmentComponent::BeginPlay()
{
    Super::BeginPlay();
    Equipment.Owner = this;
    if (bPreloadAssets && WeaponTable)
    {
#if WITH_EDITOR
        // Start on-demand PIE compilation before the first swing reaches its hit window.
        if (CombatAnimations && GetWorld()->WorldType == EWorldType::PIE && GetNetMode() != NM_DedicatedServer)
        {
            TSet<UNiagaraSystem*> Effects;
            for (const auto& Pair : CombatAnimations->Animations)
            {
                const auto* Montage = Cast<UAnimMontage>(Pair.Value.Get());
                if (!Montage) continue;
                for (const auto& Event : Montage->Notifies)
                {
                    if (const auto* Effect = Cast<UAnimNotify_PlayNiagaraEffect>(Event.Notify))
                        Effects.Add(Effect->Template);
                    if (const auto* Timed = Cast<UAnimNotifyState_TimedNiagaraEffect>(Event.NotifyStateClass))
                        Effects.Add(Timed->Template);
                }
            }
            for (auto* Effect : Effects)
                if (Effect && Effect->NeedsRequestCompile()) Effect->RequestCompile(false);
        }
#endif
        for (const FName Row : WeaponTable->GetRowNames())
        {
            LoadRow(Row);
        }
    }
    if (GetOwner()->HasAuthority())
    {
        for (const FCTEquipmentSlotDef& Slot : Slots)
        {
            if (!Slot.DefaultRow.IsNone())
            {
                FName Replaced;
                EquipToSlot(Slot.SlotTag, Slot.DefaultRow, Replaced);
            }
        }
    }
    Refresh();
    DiscoverAbilitySystem();
    if (!AbilitySystem.IsValid())
    {
        GetWorld()->GetTimerManager().SetTimer(ASCRetry, this, &ThisClass::DiscoverAbilitySystem, 0.1f, true);
    }
}

void UCTEquipmentComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    bStopping = true;
    if (LayerMesh.IsValid())
    {
        LayerMesh->OnAnimInitialized.RemoveDynamic(this, &ThisClass::OnLayerAnimInitialized);
    }
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(ASCRetry);
    }
    RemoveAbilityBinding();
    if (LayerAnimInstance.IsValid() && LinkedLayer)
    {
        LayerAnimInstance->UnlinkAnimClassLayers(LinkedLayer);
    }
    for (const auto& Pair : LocalActors)
    {
        if (IsValid(Pair.Value))
        {
            Pair.Value->OnUnequipped();
            Pair.Value->Destroy();
        }
    }
    LocalActors.Reset();
    for (auto& Pair : RowLoads)
    {
        if (Pair.Value)
        {
            Pair.Value->CancelHandle();
        }
    }
    RowLoads.Reset();
    Super::EndPlay(Reason);
}

UCTEquipmentComponent* UCTEquipmentComponent::FindEquipment(AActor* Actor)
{
    if (!Actor)
    {
        return nullptr;
    }
    if (Actor->Implements<UCTEquipmentOwner>())
    {
        if (UCTEquipmentComponent* Component = ICTEquipmentOwner::Execute_GetEquipmentComponent(Actor))
        {
            return Component;
        }
    }
    return Actor->FindComponentByClass<UCTEquipmentComponent>();
}

void UCTEquipmentComponent::DiscoverAbilitySystem()
{
    UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner(), true);
    if (!ASC)
    {
        if (const APawn* Pawn = Cast<APawn>(GetOwner()))
        {
            ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn->GetPlayerState(), true);
        }
    }
    InitializeWithAbilitySystem(ASC);
}

void UCTEquipmentComponent::InitializeWithAbilitySystem(UAbilitySystemComponent* ASC)
{
    if (!GetOwner() || bStopping || bRefreshing)
    {
        return;
    }
    // A PlayerState ASC may arrive before its avatar is initialized.
    if (ASC && ((!ASC->GetAvatarActor() && GetOwner()->HasAuthority()) ||
        (ASC->GetAvatarActor() && ASC->GetAvatarActor() != GetOwner())))
    {
        return;
    }
    if (AbilitySystem.Get() != ASC)
    {
        RemoveAbilityBinding();
        AbilitySystem = ASC;
    }
    if (ASC)
    {
        GetWorld()->GetTimerManager().ClearTimer(ASCRetry);
    }
    Refresh();
}

void UCTEquipmentComponent::RemoveAbilityBinding()
{
    if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
    {
        ASC->RemoveLooseGameplayTags(AppliedTags);
        GrantedHandles.TakeFromAbilitySystem(ASC);
    }
    AppliedTags.Reset();
    GrantedHandles = {};
    GrantedRow = NAME_None;
    GrantedInstance = INDEX_NONE;
    AbilitySystem.Reset();
}

bool UCTEquipmentComponent::CanModify() const
{
    return GetOwner() && GetOwner()->HasAuthority() && !bStopping && !bRefreshing;
}

bool UCTEquipmentComponent::IsConfiguredSlot(FGameplayTag Slot) const
{
    return Slot.IsValid() && Slots.ContainsByPredicate([Slot](const FCTEquipmentSlotDef& Def) { return Def.SlotTag == Slot; });
}

const FCTEquipmentEntry* UCTEquipmentComponent::FindEntry(FGameplayTag Slot) const
{
    return Equipment.Entries.FindByPredicate([Slot](const FCTEquipmentEntry& Entry) { return Entry.SlotTag == Slot; });
}

const FCTWeaponRow* UCTEquipmentComponent::FindRow(FName RowName) const
{
    return WeaponTable && WeaponTable->GetRowStruct() == FCTWeaponRow::StaticStruct() && !RowName.IsNone()
        ? WeaponTable->FindRow<FCTWeaponRow>(RowName, TEXT("Equipment"), false)
        : nullptr;
}

FName UCTEquipmentComponent::GetWeaponInSlot(FGameplayTag Slot) const
{
    const FCTEquipmentEntry* Entry = FindEntry(Slot);
    return Entry ? Entry->RowName : NAME_None;
}

ECTEquipState UCTEquipmentComponent::GetEquipState() const
{
    const FCTEquipmentEntry* Entry = FindEntry(Selection.Slot);
    return Entry && Entry->InstanceId == Selection.InstanceId ? Selection.State : ECTEquipState::Unequipped;
}

const FCTWeaponRow* UCTEquipmentComponent::GetSelectedRow() const
{
    const FCTWeaponRow* Row = FindRow(GetWeaponInSlot(Selection.Slot));
    return Row ? Row : FindRow(UnarmedRow);
}

bool UCTEquipmentComponent::GetActiveWeaponRow(FCTWeaponRow& OutRow) const
{
    const FCTWeaponRow* Row = GetSelectedRow();
    OutRow = Row ? *Row : FCTWeaponRow();
    return Row != nullptr;
}

const FCTWeaponPoseFragment* UCTEquipmentComponent::GetHeldWeaponPose() const
{
    const FCTEquipmentEntry* Entry = FindEntry(Selection.Slot);
    if (!Entry || !IsValid(Entry->Actor) ||
        (Entry->InstanceId == VisualInstance ? VisualState : GetEquipState()) != ECTEquipState::Equipped)
    {
        return nullptr;
    }
    const FCTWeaponRow* Row = FindRow(Entry->RowName);
    if (Row)
    {
        for (const FInstancedStruct& Fragment : Row->Fragments)
        {
            if (const auto* Pose = Fragment.GetPtr<FCTWeaponPoseFragment>())
            {
                return Pose;
            }
        }
    }
    return nullptr;
}

const FCTHitReactionConfig* UCTEquipmentComponent::GetHitReactionConfig() const
{
    if (GetEquipState() == ECTEquipState::Equipped)
    {
        if (const auto* Row = GetSelectedRow(); Row && Row->HitReaction.IsConfigured())
        {
            return &Row->HitReaction;
        }
    }
    const auto* Unarmed = FindRow(UnarmedRow);
    return Unarmed && Unarmed->HitReaction.IsConfigured() ? &Unarmed->HitReaction : nullptr;
}

ACTEquipmentActor* UCTEquipmentComponent::GetActiveWeaponActor() const
{
    const FCTEquipmentEntry* Entry = FindEntry(Selection.Slot);
    return Entry ? Entry->Actor.Get() : nullptr;
}

const FInstancedStruct* UCTEquipmentComponent::FindFragmentInternal(const UScriptStruct* FragmentStruct) const
{
    const FCTWeaponRow* Row = GetSelectedRow();
    return Row && FragmentStruct ? Row->Fragments.FindByPredicate([FragmentStruct](const FInstancedStruct& Fragment)
    {
        const UScriptStruct* Struct = Fragment.GetScriptStruct();
        return Struct && Struct->IsChildOf(FragmentStruct);
    }) : nullptr;
}

bool UCTEquipmentComponent::FindFragmentByStruct(const UScriptStruct* FragmentStruct, FInstancedStruct& OutFragment) const
{
    const FInstancedStruct* Fragment = FindFragmentInternal(FragmentStruct);
    OutFragment = Fragment ? *Fragment : FInstancedStruct();
    return Fragment != nullptr;
}

bool UCTEquipmentComponent::EquipToSlot(FGameplayTag Slot, FName RowName, FName& OutReplacedRow)
{
    OutReplacedRow = NAME_None;
    const FCTWeaponRow* Row = FindRow(RowName);
    if (!CanModify() || !IsConfiguredSlot(Slot) || !Row || !Row->AllowedSlots.HasTagExact(Slot) ||
        Row->WeaponType == CTGameplayTags::WeaponUnarmed)
    {
        return false;
    }

    FCTEquipmentEntry* Existing = Equipment.Entries.FindByPredicate([Slot](const FCTEquipmentEntry& Entry) { return Entry.SlotTag == Slot; });
    if (Existing && Existing->RowName == RowName)
    {
        return true;
    }
    FCTEquipmentEntry& Entry = Existing ? *Existing : Equipment.Entries.AddDefaulted_GetRef();
    OutReplacedRow = Entry.RowName;
    Entry.SlotTag = Slot;
    Entry.RowName = RowName;
    Entry.InstanceId = ++NextInstance;
    Entry.Actor = nullptr;
    Equipment.MarkItemDirty(Entry);

    if (!Selection.Slot.IsValid() || Selection.Slot == Slot)
    {
        Selection = {Slot, ECTEquipState::Unequipped, Entry.InstanceId};
        VisualInstance = INDEX_NONE;
    }
    Refresh();
    GetOwner()->ForceNetUpdate();
    return true;
}

bool UCTEquipmentComponent::ClearSlot(FGameplayTag Slot)
{
    if (!CanModify())
    {
        return false;
    }
    const int32 Index = Equipment.Entries.IndexOfByPredicate([Slot](const FCTEquipmentEntry& Entry) { return Entry.SlotTag == Slot; });
    if (Index == INDEX_NONE)
    {
        return false;
    }
    Equipment.Entries.RemoveAt(Index);
    Equipment.MarkArrayDirty();
    if (Selection.Slot == Slot)
    {
        Selection = {};
        VisualInstance = INDEX_NONE;
    }
    Refresh();
    GetOwner()->ForceNetUpdate();
    return true;
}

bool UCTEquipmentComponent::SetActiveSlot(FGameplayTag Slot)
{
    const FCTEquipmentEntry* Entry = FindEntry(Slot);
    if (!CanModify() || (Slot.IsValid() && !Entry))
    {
        return false;
    }
    if (Selection.Slot != Slot)
    {
        Selection = {Slot, ECTEquipState::Unequipped, Entry ? Entry->InstanceId : INDEX_NONE};
        VisualInstance = INDEX_NONE;
        Refresh();
        GetOwner()->ForceNetUpdate();
    }
    return true;
}

bool UCTEquipmentComponent::SetEquipState(ECTEquipState State)
{
    if (!CanModify() || State > ECTEquipState::Unequipping ||
        (State != ECTEquipState::Unequipped && !FindEntry(Selection.Slot)))
    {
        return false;
    }
    if (Selection.State != State)
    {
        Selection.State = State;
        OnRep_Selection();
        GetOwner()->ForceNetUpdate();
    }
    return true;
}

void UCTEquipmentComponent::OnRep_Selection()
{
    if (VisualInstance != Selection.InstanceId || Selection.State == VisualState || Selection.State == ECTEquipState::Unequipped)
    {
        VisualInstance = INDEX_NONE;
    }
    Refresh();
}

FGameplayTag UCTEquipmentComponent::GetCycleTarget(bool bNext) const
{
    const int32 Count = Slots.Num();
    const int32 Current = Slots.IndexOfByPredicate([this](const FCTEquipmentSlotDef& Slot) { return Slot.SlotTag == Selection.Slot; });
    const int32 Start = Current == INDEX_NONE ? (bNext ? Count - 1 : 0) : Current;
    for (int32 Step = 1; Step <= Count; ++Step)
    {
        const FGameplayTag Slot = Slots[(Start + (bNext ? Step : -Step) + Count) % Count].SlotTag;
        if (FindEntry(Slot))
        {
            return Slot;
        }
    }
    return {};
}

FGameplayTag UCTEquipmentComponent::ResolveRequestedSlot(const FGameplayEventData* Event) const
{
    if (!Event)
    {
        return {};
    }
    if (Event->EventTag == CTGameplayTags::EventCycle)
    {
        return GetCycleTarget(Event->EventMagnitude >= 0.f);
    }
    for (const FGameplayTag Slot : Event->TargetTags)
    {
        if (IsConfiguredSlot(Slot) && FindEntry(Slot))
        {
            return Slot;
        }
    }
    return {};
}

bool UCTEquipmentComponent::RequestActivateSlot(FGameplayTag Slot)
{
    if (!AbilitySystem.IsValid() || !FindEntry(Slot))
    {
        return false;
    }
    FGameplayEventData Event;
    Event.EventTag = CTGameplayTags::EventRequestSlot;
    Event.Instigator = GetOwner();
    Event.Target = GetOwner();
    Event.TargetTags.AddTag(Slot);
    return AbilitySystem->HandleGameplayEvent(Event.EventTag, &Event) > 0;
}

bool UCTEquipmentComponent::RequestCycleSlot(bool bNext)
{
    if (!AbilitySystem.IsValid() || !GetCycleTarget(bNext).IsValid())
    {
        return false;
    }
    FGameplayEventData Event;
    Event.EventTag = CTGameplayTags::EventCycle;
    Event.Instigator = GetOwner();
    Event.Target = GetOwner();
    Event.EventMagnitude = bNext ? 1.f : -1.f;
    return AbilitySystem->HandleGameplayEvent(Event.EventTag, &Event) > 0;
}

USceneComponent* UCTEquipmentComponent::GetAttachmentTarget_Implementation() const
{
    if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        return Character->GetMesh();
    }
    if (USkeletalMeshComponent* Mesh = GetOwner()->FindComponentByClass<USkeletalMeshComponent>())
    {
        return Mesh;
    }
    return GetOwner()->GetRootComponent();
}

void UCTEquipmentComponent::LoadRow(FName RowName)
{
    const FCTWeaponRow* Row = FindRow(RowName);
    if (!Row)
    {
        return;
    }
    const auto OnLoaded = FStreamableDelegate::CreateUObject(this, &ThisClass::Refresh);
    TSharedPtr<FStreamableHandle>* Handle = RowLoads.Find(RowName);
    if (!Handle)
    {
        TArray<FSoftObjectPath> Paths;
        Row->GetAssetPaths(Paths);
        Handle = &RowLoads.Add(RowName);
        if (!Paths.IsEmpty())
        {
            *Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, OnLoaded);
        }
    }
}

bool UCTEquipmentComponent::IsRowReady(FName RowName) const
{
    const auto* Handle = RowLoads.Find(RowName);
    return Handle && (!Handle->IsValid() || (*Handle)->HasLoadCompleted());
}

void UCTEquipmentComponent::Refresh()
{
    if (!HasBegunPlay() || bRefreshing || bStopping)
    {
        return;
    }
    TGuardValue<bool> Guard(bRefreshing, true);
    LoadRow(UnarmedRow);
    for (const FCTEquipmentEntry& Entry : Equipment.Entries)
    {
        LoadRow(Entry.RowName);
    }
    RefreshVisuals();
    RefreshAbilitySystem();
    RefreshNotifications();
}

void UCTEquipmentComponent::RefreshVisuals()
{
    for (auto It = LocalActors.CreateIterator(); It; ++It)
    {
        if (!Equipment.Entries.ContainsByPredicate([Id = It.Key()](const FCTEquipmentEntry& Entry) { return Entry.InstanceId == Id; }))
        {
            if (IsValid(It.Value()))
            {
                It.Value()->OnUnequipped();
                It.Value()->Destroy();
            }
            It.RemoveCurrent();
        }
    }
    USceneComponent* Target = GetAttachmentTarget();
    const ECTEquipState State = GetEquipState();
    for (FCTEquipmentEntry& Entry : Equipment.Entries)
    {
        Entry.Actor = LocalActors.FindRef(Entry.InstanceId);
        const FCTWeaponRow* Row = FindRow(Entry.RowName);
        if (!IsValid(Entry.Actor) && Target && Row && IsRowReady(Entry.RowName))
        {
            UClass* Class = Row->ActorClass.IsNull() ? DefaultActorClass.Get() : Row->ActorClass.Get();
            const FTransform Transform = Target->GetComponentTransform();
            FActorSpawnParameters Params;
            Params.Owner = GetOwner();
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            Params.bDeferConstruction = true;
            Entry.Actor = GetWorld()->SpawnActor<ACTEquipmentActor>(Class ? Class : ACTEquipmentActor::StaticClass(), Transform, Params);
            if (IsValid(Entry.Actor))
            {
                Entry.Actor->SetReplicates(false);
                Entry.Actor->FinishSpawning(Transform);
                Entry.Actor->AttachToComponent(Target, FAttachmentTransformRules::KeepWorldTransform);
                LocalActors.Add(Entry.InstanceId, Entry.Actor);
                Entry.Actor->Initialize(*Row, Target);
            }
        }
        if (IsValid(Entry.Actor))
        {
            const ECTEquipState Attachment = Entry.InstanceId == VisualInstance ? VisualState
                : Entry.SlotTag == Selection.Slot ? State : ECTEquipState::Unequipped;
            Entry.Actor->ApplyState(Attachment);
        }
    }

    RefreshLinkedAnimLayer(Cast<USkeletalMeshComponent>(Target));
}

void UCTEquipmentComponent::OnLayerAnimInitialized()
{
    if (!bStopping)
    {
        // InitAnim may rebuild the layer instances without changing the host pointer.
        LayerAnimInstance.Reset();
        RefreshLinkedAnimLayer(LayerMesh.Get());
    }
}

void UCTEquipmentComponent::RefreshLinkedAnimLayer(USkeletalMeshComponent* Mesh)
{
    if (LayerMesh.Get() != Mesh)
    {
        if (LayerMesh.IsValid())
        {
            LayerMesh->OnAnimInitialized.RemoveDynamic(this, &ThisClass::OnLayerAnimInitialized);
        }
        LayerMesh = Mesh;
        if (Mesh)
        {
            Mesh->OnAnimInitialized.AddUniqueDynamic(this, &ThisClass::OnLayerAnimInitialized);
        }
    }

    // Match ACTEquipmentActor::ApplyState, including the interval before the sheath notify.
    const FCTEquipmentEntry* Entry = FindEntry(Selection.Slot);
    const ECTEquipState State = Entry && Entry->InstanceId == VisualInstance ? VisualState : GetEquipState();
    const bool bHeld = State == ECTEquipState::Equipped || State == ECTEquipState::Unequipping;
    const FCTWeaponRow* Row = FindRow(Entry && bHeld ? Entry->RowName : UnarmedRow);
    UClass* Layer = Row ? Row->LinkedAnimLayer.Get() : nullptr;
    if (!Layer && bHeld)
    {
        const FCTWeaponRow* Fallback = FindRow(UnarmedRow);
        Layer = Fallback ? Fallback->LinkedAnimLayer.Get() : nullptr;
    }
    UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    if (LinkedLayer != Layer || LayerAnimInstance.Get() != Anim)
    {
        if (LinkedLayer && LayerAnimInstance.IsValid())
        {
            LayerAnimInstance->UnlinkAnimClassLayers(LinkedLayer);
        }
        LinkedLayer = Layer;
        LayerAnimInstance = Anim;
        if (LinkedLayer && Anim)
        {
            Anim->LinkAnimClassLayers(LinkedLayer);
        }
    }
}

void UCTEquipmentComponent::ApplyVisualAttachment(ECTEquipState State)
{
    ApplySlotAttachment(Selection.Slot, State);
}

void UCTEquipmentComponent::ApplySlotAttachment(FGameplayTag Slot, ECTEquipState State)
{
    const FCTEquipmentEntry* Entry = FindEntry(Slot);
    if (Entry && (State == ECTEquipState::Equipped || State == ECTEquipState::Unequipped))
    {
        VisualInstance = Entry->InstanceId;
        VisualState = State;
        if (IsValid(Entry->Actor))
        {
            Entry->Actor->ApplyState(State);
        }
        if (!bStopping && Slot == Selection.Slot)
        {
            RefreshLinkedAnimLayer(Cast<USkeletalMeshComponent>(GetAttachmentTarget()));
        }
    }
}

void UCTEquipmentComponent::ResetVisualAttachment()
{
    VisualInstance = INDEX_NONE;
    if (!bStopping && !bRefreshing)
    {
        RefreshVisuals();
    }
}

void UCTEquipmentComponent::RefreshAbilitySystem()
{
    UAbilitySystemComponent* ASC = AbilitySystem.Get();
    if (!ASC)
    {
        return;
    }
    const ECTEquipState State = GetEquipState();
    const FCTEquipmentEntry* Equipped = State == ECTEquipState::Equipped ? FindEntry(Selection.Slot) : nullptr;
    const FName EffectiveRow = Equipped ? Equipped->RowName : UnarmedRow;
    const int32 Instance = Equipped ? Equipped->InstanceId : INDEX_NONE;
    const FCTWeaponRow* Row = FindRow(EffectiveRow);

    FGameplayTagContainer DesiredTags = Row ? Row->GrantedTags : FGameplayTagContainer();
    if (Row && Row->WeaponType.IsValid())
    {
        DesiredTags.AddTag(Row->WeaponType);
    }
    DesiredTags.AddTag(GetStateTag(State));
    const FGameplayTag Active = GetActiveSlotTag(Selection.Slot);
    if (Active.IsValid())
    {
        DesiredTags.AddTag(Active);
    }

    if (GetOwner()->HasAuthority() && (GrantedRow != EffectiveRow || GrantedInstance != Instance))
    {
        GrantedHandles.TakeFromAbilitySystem(ASC);
        GrantedRow = NAME_None;
        GrantedInstance = INDEX_NONE;
    }
    for (const FGameplayTag Tag : AppliedTags)
    {
        if (!DesiredTags.HasTagExact(Tag))
        {
            ASC->RemoveLooseGameplayTag(Tag);
        }
    }
    for (const FGameplayTag Tag : DesiredTags)
    {
        if (!AppliedTags.HasTagExact(Tag))
        {
            ASC->AddLooseGameplayTag(Tag);
        }
    }
    AppliedTags = DesiredTags;

    if (GetOwner()->HasAuthority() && Row && IsRowReady(EffectiveRow) && GrantedRow.IsNone())
    {
        GrantedRow = EffectiveRow;
        GrantedInstance = Instance;
        TSet<const UCTAbilitySet*> Given;
        for (const auto& Reference : Row->AbilitySets)
        {
            if (const UCTAbilitySet* Set = Reference.Get(); Set && !Given.Contains(Set))
            {
                Given.Add(Set);
                Set->GiveToAbilitySystem(ASC, GrantedHandles, this);
            }
        }
    }
}

void UCTEquipmentComponent::RefreshNotifications()
{
    TMap<FGameplayTag, int32> Current;
    for (const FCTEquipmentEntry& Entry : Equipment.Entries)
    {
        Current.Add(Entry.SlotTag, Entry.InstanceId);
        const int32* Previous = PublishedEntries.Find(Entry.SlotTag);
        if (!Previous || *Previous != Entry.InstanceId)
        {
            OnSlotChanged.Broadcast(Entry.SlotTag, Entry.RowName);
            BroadcastChange(Entry.SlotTag, Entry.RowName);
        }
    }
    for (const auto& Previous : PublishedEntries)
    {
        if (!Current.Contains(Previous.Key))
        {
            OnSlotChanged.Broadcast(Previous.Key, NAME_None);
            BroadcastChange(Previous.Key, NAME_None);
        }
    }
    PublishedEntries = MoveTemp(Current);

    const ECTEquipState State = GetEquipState();
    if (PublishedSlot != Selection.Slot || PublishedState != State)
    {
        const bool bSlotChanged = PublishedSlot != Selection.Slot;
        const bool bStateChanged = PublishedState != State;
        PublishedSlot = Selection.Slot;
        PublishedState = State;
        if (bSlotChanged)
        {
            OnActiveSlotChanged.Broadcast(PublishedSlot);
        }
        if (bStateChanged)
        {
            OnEquipStateChanged.Broadcast(State);
        }
        BroadcastChange(PublishedSlot, GetWeaponInSlot(PublishedSlot));
    }
}

void UCTEquipmentComponent::BroadcastChange(FGameplayTag Slot, FName RowName)
{
    if (UGameplayMessageSubsystem::HasInstance(this))
    {
        UGameplayMessageSubsystem::Get(this).BroadcastMessage(CTGameplayTags::MessageChanged,
            FCTEquipmentChangedMessage{this, Slot, Selection.Slot, RowName, GetEquipState()});
    }
}

ACTWeaponPickup* UCTEquipmentComponent::SpawnPickup(FName RowName, FVector Impulse, const FTransform& Transform)
{
    const FCTWeaponRow* Row = FindRow(RowName);
    if (!Row || !Row->bDroppable || Row->WeaponType == CTGameplayTags::WeaponUnarmed ||
        (!Row->PickupClass.IsNull() && !Row->PickupClass.IsValid()))
    {
        return nullptr;
    }
    UClass* Class = Row->PickupClass.IsNull() ? ACTWeaponPickup::StaticClass() : Row->PickupClass.Get();
    ACTWeaponPickup* Pickup = GetWorld()->SpawnActorDeferred<ACTWeaponPickup>(Class, Transform, nullptr, nullptr,
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (Pickup)
    {
        Pickup->Initialize(WeaponTable, RowName);
        Pickup->FinishSpawning(Transform);
        Pickup->ApplyDropImpulse(Impulse);
    }
    return IsValid(Pickup) ? Pickup : nullptr;
}

bool UCTEquipmentComponent::DropSlot(FGameplayTag Slot, FVector Impulse)
{
    if (!CanModify() || Impulse.ContainsNaN())
    {
        return false;
    }
    FTransform Transform = GetOwner()->GetActorTransform();
    Transform.AddToTranslation(GetOwner()->GetActorForwardVector() * 80.f);
    ACTWeaponPickup* Pickup = SpawnPickup(GetWeaponInSlot(Slot), Impulse, Transform);
    if (!Pickup)
    {
        return false;
    }
    if (!ClearSlot(Slot))
    {
        Pickup->Destroy();
        return false;
    }
    return true;
}

bool UCTEquipmentComponent::PickupWeapon(ACTWeaponPickup* Pickup)
{
    if (!CanModify() || !IsValid(Pickup) || Pickup->GetWeaponTable() != WeaponTable || !Pickup->Claim())
    {
        return false;
    }
    const FName RowName = Pickup->GetRowName();
    const FCTWeaponRow* Row = FindRow(RowName);
    if (!Row || Row->WeaponType == CTGameplayTags::WeaponUnarmed)
    {
        Pickup->Release();
        return false;
    }
    FGameplayTag Destination;
    for (const FCTEquipmentSlotDef& Slot : Slots)
    {
        if (Row->AllowedSlots.HasTagExact(Slot.SlotTag) && !FindEntry(Slot.SlotTag))
        {
            Destination = Slot.SlotTag;
            break;
        }
    }

    ACTWeaponPickup* ReplacedPickup = nullptr;
    if (!Destination.IsValid() && Row->AllowedSlots.HasTagExact(Selection.Slot))
    {
        Destination = Selection.Slot;
        FTransform Transform = Pickup->GetActorTransform();
        Transform.AddToTranslation(FVector(0, 0, 24));
        ReplacedPickup = SpawnPickup(GetWeaponInSlot(Destination), GetOwner()->GetActorForwardVector() * 150.f, Transform);
        if (!ReplacedPickup)
        {
            Pickup->Release();
            return false;
        }
    }
    FName Replaced;
    if (!Destination.IsValid() || !EquipToSlot(Destination, RowName, Replaced))
    {
        if (ReplacedPickup)
        {
            ReplacedPickup->Destroy();
        }
        Pickup->Release();
        return false;
    }
    Pickup->Destroy();
    return true;
}

#if WITH_EDITOR
EDataValidationResult UCTEquipmentComponent::IsDataValid(FDataValidationContext& Context) const
{
    const EDataValidationResult Parent = Super::IsDataValid(Context);
    const auto PreviousErrors = Context.GetNumErrors();
    if (!WeaponTable || WeaponTable->GetRowStruct() != FCTWeaponRow::StaticStruct())
    {
        Context.AddError(INVTEXT("Equipment requires a data table using CTWeaponRow."));
    }
    const FCTWeaponRow* Unarmed = FindRow(UnarmedRow);
    if (!Unarmed || Unarmed->WeaponType != CTGameplayTags::WeaponUnarmed || Unarmed->bDroppable)
    {
        Context.AddError(INVTEXT("Unarmed Row must reference a non-droppable Weapon.Type.Unarmed row."));
    }
    TSet<FGameplayTag> Seen;
    for (const FCTEquipmentSlotDef& Slot : Slots)
    {
        if (!Slot.SlotTag.IsValid() || Seen.Contains(Slot.SlotTag))
        {
            Context.AddError(FText::Format(INVTEXT("Missing or repeated equipment slot: {0}."), FText::FromString(Slot.SlotTag.ToString())));
        }
        Seen.Add(Slot.SlotTag);
        if (!Slot.DefaultRow.IsNone())
        {
            const FCTWeaponRow* Default = FindRow(Slot.DefaultRow);
            if (!Default || !Default->AllowedSlots.HasTagExact(Slot.SlotTag))
            {
                Context.AddError(FText::Format(INVTEXT("Default row {0} is missing or does not allow slot {1}."),
                    FText::FromName(Slot.DefaultRow), FText::FromString(Slot.SlotTag.ToString())));
            }
        }
        if (Slot.SlotTag.IsValid() && !GetActiveSlotTag(Slot.SlotTag).IsValid())
        {
            Context.AddWarning(FText::Format(INVTEXT("Register the corresponding Equipment.Slot.Active tag for {0}."),
                FText::FromString(Slot.SlotTag.ToString())));
        }
    }
    return Parent == EDataValidationResult::Invalid || Context.GetNumErrors() > PreviousErrors
        ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
