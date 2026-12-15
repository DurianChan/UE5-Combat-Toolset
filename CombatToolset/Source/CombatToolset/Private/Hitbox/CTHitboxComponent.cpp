#include "Hitbox/CTHitboxComponent.h"
#include "Animation/CTCombatAnimSet.h"

#include "Abilities/CTAbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CTGameplayTags.h"
#include "Combo/CTGA_MeleeCombo.h"
#include "Hitbox/CTHitReports.h"
#include "GameFramework/Pawn.h"
#include "Equipment/CTEquipmentActor.h"
#include "Equipment/CTEquipmentComponent.h"
#include "Hitbox/CTHitPayloadProvider.h"
#include "Hitbox/CTHitboxQuery.h"

namespace
{
struct FPose
{
    FTransform Actor;
    FTransform RelativeMesh;
    FVector Start;
    FVector End;

    FTransform WorldMesh() const { return RelativeMesh * Actor; }
};

struct FTrace
{
    FCTMeleeTraceDef Def;
    TWeakObjectPtr<UMeshComponent> Mesh;
    TOptional<FPose> Previous;
};

struct FCandidate
{
    FHitResult Hit;
    double DistanceSquared = 0;
};

FPose SamplePose(const AActor& Owner, const UMeshComponent& Mesh, const FCTMeleeTraceDef& Def)
{
    const FTransform Actor = Owner.GetActorTransform();
    return {Actor, Mesh.GetComponentTransform().GetRelativeTransform(Actor),
        Mesh.GetSocketTransform(Def.StartSocket, RTS_Component).TransformPosition(Def.StartOffset),
        Mesh.GetSocketTransform(Def.EndSocket, RTS_Component).TransformPosition(Def.EndOffset)};
}

FPose Interpolate(const FPose& A, const FPose& B, float Alpha)
{
    FPose Result;
    Result.Actor.Blend(A.Actor, B.Actor, Alpha);
    Result.RelativeMesh.Blend(A.RelativeMesh, B.RelativeMesh, Alpha);
    Result.Start = FMath::Lerp(A.Start, B.Start, Alpha);
    Result.End = FMath::Lerp(A.End, B.End, Alpha);
    return Result;
}

UGameplayAbility* FindPlayingAbility(UAbilitySystemComponent* ASC, USkeletalMeshComponent* Mesh,
    UAnimSequenceBase* Animation, int32 Playback)
{
    UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    const auto* Instance = Anim ? Anim->GetMontageInstanceForID(Playback) : nullptr;
    UGameplayAbility* Ability = ASC ? ASC->GetAnimatingAbility() : nullptr;
    return Ability && Ability->IsActive() && Instance && Instance->Montage == Animation &&
        ASC->GetCurrentMontage() == Animation && Anim->GetActiveInstanceForMontage(Instance->Montage) == Instance ? Ability : nullptr;
}
}

struct FCTActiveHitWindow
{
    FCTHitPayload Payload;
    FCTHitPolicy Policy;
    FCTHitReport Report;
    int32 Playback = INDEX_NONE;
    uint64 ReportSource = 0;
    FCTHitRecords Records;
    TArray<FTrace> Traces;
    bool bClosing = false;
    bool bSweeping = false;
};

UCTHitboxComponent::UCTHitboxComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
    PrimaryComponentTick.bRunOnAnyThread = false;
}

void UCTHitboxComponent::BeginPlay()
{
    Super::BeginPlay();
    if (auto* Owner = GetOwner(); Owner && Owner->GetWorld()->IsGameWorld())
    {
        if (auto* Mesh = CTHitboxQuery::FindMesh(GetOwner()))
        {
            AddTickPrerequisiteComponent(Mesh);
            if (Mesh->VisibilityBasedAnimTickOption != EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones)
            {
                UE_LOG(LogTemp, Warning, TEXT("%s: CT Hitbox requires AlwaysTickPoseAndRefreshBones on detecting machines."), *Mesh->GetPathName());
            }
        }
    }
}

void UCTHitboxComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    bStopping = true;
    if (auto* ASC = BoundASC.Get())
    {
        ASC->OnAbilityEnded.RemoveAll(this);
    }
    if (auto* Reports = GetWorld()->GetSubsystem<UCTHitReports>())
    {
        for (const auto& Pair : Windows)
        {
            Reports->Close(Pair.Value->ReportSource);
        }
    }
    Windows.Reset();
    NotifyWindows.Reset();
    Super::EndPlay(Reason);
}

void UCTHitboxComponent::OnAbilityEnded(const FAbilityEndedData& Data)
{
    EndWindowsFromSource(Data.AbilityThatEnded);
}

FCTHitWindowHandle UCTHitboxComponent::BeginWindow(const FGameplayTagContainer& Tags, const FCTHitPolicy& Policy,
    const FCTHitPayload& Payload)
{
    return CTHitboxQuery::IsServer(GetOwner()) && Payload.DamageSpec.IsValid()
        ? OpenWindow(Tags, Policy, Payload, nullptr, INDEX_NONE) : FCTHitWindowHandle{};
}

FCTHitWindowHandle UCTHitboxComponent::OpenWindow(const FGameplayTagContainer& Tags, const FCTHitPolicy& Policy,
    const FCTHitPayload& Payload, UAnimSequenceBase* Animation, int32 Playback)
{
    AActor* Owner = GetOwner();
    if (bStopping || !UCTHitLibrary::ShouldDetect(Owner))
    {
        return {};
    }
    const auto* Equipment = UCTEquipmentComponent::FindEquipment(Owner);
    const bool bArmed = Equipment && Equipment->GetEquipState() == ECTEquipState::Equipped;
    const auto* Weapon = bArmed ? Equipment->GetActiveWeaponActor() : nullptr;
    const auto* Row = Equipment ? Equipment->FindRow(bArmed ? Equipment->GetWeaponInSlot(Equipment->GetActiveSlot())
        : Equipment->UnarmedRow) : nullptr;
    if (!Row)
    {
        return {};
    }
    const auto Window = MakeShared<FCTActiveHitWindow>();
    Window->Policy = Policy;
    Window->Payload = Payload;
    Window->Report.Animation = Animation;
    Window->Report.HitIndex = Payload.HitIndex;
    Window->Playback = Playback;
    for (const FInstancedStruct& Item : Row->Fragments)
    {
        if (const auto* Fragment = Item.GetPtr<FCTHitboxFragment>())
        {
            for (const FCTMeleeTraceDef& Def : Fragment->Traces)
            {
                const bool bSelected = Tags.IsEmpty() ? !bArmed || Def.HitboxTag == CTGameplayTags::PartMainHand
                    : Tags.HasTagExact(Def.HitboxTag);
                if (!bSelected)
                {
                    continue;
                }
                UMeshComponent* Mesh = Def.Source == ECTHitMeshSource::CharacterMesh
                    ? CTHitboxQuery::FindMesh(Owner) : (Weapon ? Weapon->GetMeshByPart(Def.WeaponPart) : nullptr);
                if (Mesh && (Def.StartSocket.IsNone() || Mesh->DoesSocketExist(Def.StartSocket)) &&
                    (Def.EndSocket.IsNone() || Mesh->DoesSocketExist(Def.EndSocket)))
                {
                    Window->Traces.Add({Def, Mesh, {}});
                }
            }
        }
    }
    if (Window->Traces.IsEmpty())
    {
        return {};
    }
    if (Animation)
    {
        FCTReportSource Source;
        Source.Attacker = Owner;
        Source.Animation = Animation;
        Source.Payload = Payload;
        Source.Policy = Policy;
        Source.Playback = Playback;
        Source.Location = Owner->GetActorLocation();
        Window->ReportSource = GetWorld()->GetSubsystem<UCTHitReports>()->Register(MoveTemp(Source));
    }
    const FCTHitWindowHandle Handle{++NextWindow};
    Windows.Add(Handle.Id, Window);
    SetComponentTickEnabled(true);
    SweepWindow(*Window);
    return Windows.Contains(Handle.Id) ? Handle : FCTHitWindowHandle{};
}

void UCTHitboxComponent::EndWindow(FCTHitWindowHandle Handle)
{
    TSharedPtr<FCTActiveHitWindow> Window;
    if (!Windows.RemoveAndCopyValue(Handle.Id, Window))
    {
        return;
    }
    if (!Window->bSweeping)
    {
        SweepWindow(*Window);
    }
    Window->bClosing = true;
    GetWorld()->GetSubsystem<UCTHitReports>()->Close(Window->ReportSource);
    SetComponentTickEnabled(!Windows.IsEmpty() || !NotifyWindows.IsEmpty());
}

void UCTHitboxComponent::EndWindowsFromSource(const UObject* Source)
{
    if (!Source)
    {
        return;
    }
    TArray<FNotifyWindow> Closing;
    for (int32 Index = NotifyWindows.Num() - 1; Index >= 0; --Index)
    {
        if (NotifyWindows[Index].Source.Get() == Source)
        {
            Closing.Add(MoveTemp(NotifyWindows[Index]));
            NotifyWindows.RemoveAt(Index);
        }
    }
    TArray<uint64> Ids;
    for (const auto& Pair : Windows)
    {
        if (Pair.Value->Payload.SourceObject.Get() == Source)
        {
            Ids.Add(Pair.Key);
        }
    }
    for (uint64 Id : Ids)
    {
        EndWindow({Id});
    }
    for (const FNotifyWindow& Window : Closing)
    {
        SendVisualEvent(Window.VisualTags, false);
    }
}

void UCTHitboxComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    for (int32 Index = NotifyWindows.Num() - 1; Index >= 0; --Index)
    {
        const auto& Binding = NotifyWindows[Index];
        UAnimInstance* Anim = Binding.Mesh.IsValid() ? Binding.Mesh->GetAnimInstance() : nullptr;
        const auto* Instance = Anim ? Anim->GetMontageInstanceForID(Binding.Playback) : nullptr;
        if (!Instance || !Instance->IsActive())
        {
            const auto Closing = Binding;
            NotifyWindows.RemoveAtSwap(Index);
            EndWindow(Closing.Handle);
            SendVisualEvent(Closing.VisualTags, false);
        }
    }
    TArray<uint64> Ids;
    Windows.GetKeys(Ids);
    for (uint64 Id : Ids)
    {
        const auto Window = Windows.FindRef(Id);
        if (Window && Window->bClosing)
        {
            Window->bClosing = false;
            EndWindow({Id});
        }
        else if (Window)
        {
            SweepWindow(*Window);
        }
    }
}

void UCTHitboxComponent::SweepWindow(FCTActiveHitWindow& Window)
{
    TGuardValue<bool> Sweeping(Window.bSweeping, true);
    AActor* Owner = GetOwner();
    UWorld& World = *Owner->GetWorld();
    auto* AvatarMesh = CTHitboxQuery::FindMesh(Owner);
    auto* Anim = AvatarMesh ? AvatarMesh->GetAnimInstance() : nullptr;
    const auto* Instance = Anim ? Anim->GetMontageInstanceForID(Window.Playback) : nullptr;
    if (Instance && Instance->GetPlayRate() == 0.f && Window.Traces[0].Previous.IsSet())
    {
        return;
    }
    FCollisionQueryParams Params(SCENE_QUERY_STAT(CTMeleeHitbox), false, Owner);
    TArray<AActor*> Attached;
    CTHitboxQuery::GetOwnedAttachments(*Owner, Attached);
    Params.AddIgnoredActors(Attached);
    TArray<FHitResult> Hits;
    TArray<FCandidate> Candidates;
    TMap<TWeakObjectPtr<AActor>, int32> Indices;

    for (FTrace& Trace : Window.Traces)
    {
        const auto* Mesh = Trace.Mesh.Get();
        if (!Mesh)
        {
            continue;
        }
        const FPose Current = SamplePose(*Owner, *Mesh, Trace.Def);
        const FTransform CurrentTransform = Current.WorldMesh();
        const auto Collect = [&](const FVector& A, const FVector& B, const FQuat& Rotation, const FVector& Root)
        {
            CTHitboxQuery::Sweep(World, A, B, Rotation, Trace.Def.Shape, TraceChannel, Params, Hits);
            for (const FHitResult& Hit : Hits)
            {
                if (AActor* Target = Hit.GetActor())
                {
                    const double Distance = FVector::DistSquared(Root, Hit.ImpactPoint);
                    int32* Existing = Indices.Find(Target);
                    if (!Existing)
                    {
                        Indices.Add(Target, Candidates.Add({Hit, Distance}));
                    }
                    else if (Distance < Candidates[*Existing].DistanceSquared)
                    {
                        Candidates[*Existing] = {Hit, Distance};
                    }
                }
            }
        };
        const FVector Root = CurrentTransform.TransformPosition(Current.Start);
        const FVector Tip = CurrentTransform.TransformPosition(Current.End);
        if (!Trace.Previous.IsSet())
        {
            Collect(Root, Tip, CurrentTransform.GetRotation(), Root);
        }
        else
        {
            const FPose Previous = Trace.Previous.GetValue();
            FTransform OldTransform = Previous.WorldMesh();
            FVector OldRoot = OldTransform.TransformPosition(Previous.Start);
            FVector OldTip = OldTransform.TransformPosition(Previous.End);
            const double Distance = FMath::Max(FVector::Dist(OldRoot, Root), FVector::Dist(OldTip, Tip));
            const double Rotation = OldTransform.GetRotation().AngularDistance(CurrentTransform.GetRotation());
            const double Arc = Rotation * FMath::Max(Previous.End.Size(), Current.End.Size());
            const int32 Steps = FMath::CeilToInt(FMath::Clamp(FMath::Max(Distance, Arc) /
                FMath::Max(1.f, Trace.Def.MaxSubstepDistance), 1., 8.));
            const int32 Samples = FMath::Clamp(Trace.Def.SampleCount, 1, 16);
            for (int32 Step = 1; Step <= Steps; ++Step)
            {
                const FPose P = Interpolate(Previous, Current, static_cast<float>(Step) / Steps);
                const FTransform Transform = P.WorldMesh();
                const FVector A = Transform.TransformPosition(P.Start);
                const FVector B = Transform.TransformPosition(P.End);
                const FQuat Q = Transform.GetRotation();
                Collect(A, B, Q, A); // Cover between the longitudinal samples at the interpolated pose.
                for (int32 Index = 0; Index < Samples && (!OldRoot.Equals(A) || !OldTip.Equals(B)); ++Index)
                {
                    const float Alpha = Samples > 1 ? static_cast<float>(Index) / (Samples - 1) : 0.5f;
                    Collect(FMath::Lerp(OldRoot, OldTip, Alpha), FMath::Lerp(A, B, Alpha), Q, A);
                }
                OldRoot = A;
                OldTip = B;
            }
        }
        Trace.Previous = Current;
    }
    Candidates.StableSort([](const FCandidate& A, const FCandidate& B) { return A.DistanceSquared < B.DistanceSquared; });
    for (const auto& Candidate : Candidates)
    {
        if (bStopping || Window.bClosing || !IsValid(Owner))
        {
            break;
        }
        const auto& Hit = Candidate.Hit;
        FCTHitContext Context{Owner, Hit.GetActor(), Hit, &Window.Payload};
        Context.SourceLocation = Owner->GetActorLocation();
        Context.AttackerMontageInstance = Window.Playback;
        const auto Result = World.GetSubsystem<UCTHitReports>()->Confirm(Context, Window.Policy, Window.Records,
            Window.Payload.HitData, Window.Report, Window.ReportSource, true);
        CTHitboxQuery::DebugResult(World, Hit, Result);
    }
}

bool UCTHitboxComponent::ApplyDirectHit(AActor* Target, const FHitResult& Hit, const FCTHitPayload& Payload)
{
    FCTHitContext Context{GetOwner(), Target, Hit, &Payload};
    Context.bDirectMelee = true;
    if (CTHitboxQuery::IsServer(GetOwner()) && UCTHitLibrary::ResolveHit(Context))
    {
        OnHit.Broadcast(Target, Hit);
        OnLocalHit.Broadcast(Target, Hit);
        return true;
    }
    return false;
}

int32 UCTHitboxComponent::ApplyAreaHit(const FCTAreaQuery& Area, const FCTHitPayload& Payload, FVector TargetLocation)
{
    FTransform Center;
    AActor* Owner = GetOwner();
    if (!CTHitboxQuery::IsServer(Owner) || !CTHitboxQuery::MakeAreaTransform(*Owner, Area, TargetLocation, Center))
    {
        return 0;
    }
    FCTHitRecords Records;
    return CTHitboxQuery::ApplyArea(*Owner->GetWorld(), Owner, Owner, Center, TraceChannel, Area, Payload, Records, {},
        [this](const FHitResult& Hit)
        {
            if (IsValid(this))
            {
                OnHit.Broadcast(Hit.GetActor(), Hit);
                OnLocalHit.Broadcast(Hit.GetActor(), Hit);
            }
        });
}

void UCTHitboxComponent::SendVisualEvent(const FGameplayTagContainer& Tags, bool bBegin) const
{
    if (auto* ASC = UCTHitLibrary::FindAbilitySystem(GetOwner()))
    {
        FGameplayEventData Data;
        Data.EventTag = bBegin ? CTGameplayTags::HitboxBegin : CTGameplayTags::HitboxEnd;
        Data.Instigator = Data.Target = GetOwner();
        Data.TargetTags = Tags;
        ASC->HandleGameplayEvent(Data.EventTag, &Data);
    }
}

void UCTHitboxComponent::NotifyWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback,
    const UObject* Notify, const FGameplayTagContainer& Tags, const FCTHitPolicy& Policy, int32 HitIndex, bool bBegin)
{
    AActor* Owner = GetOwner();
    if (bStopping || !IsValid(Owner) || !Owner->GetWorld()->IsGameWorld())
    {
        return;
    }
    const int32 Index = NotifyWindows.IndexOfByPredicate([&](const FNotifyWindow& Item)
    {
        return Item.Mesh == Mesh && Item.Animation == Animation && Item.Notify == Notify && Item.Playback == Playback;
    });
    if (!bBegin)
    {
        if (Index != INDEX_NONE)
        {
            const FNotifyWindow Binding = NotifyWindows[Index];
            NotifyWindows.RemoveAt(Index);
            if (const auto Window = Windows.FindRef(Binding.Handle.Id))
            {
                // Branching points can run before the skeleton pose is finalized.
                Window->bClosing = true;
            }
            SendVisualEvent(Binding.VisualTags, false);
        }
        return;
    }
    UAbilitySystemComponent* ASC = UCTHitLibrary::FindAbilitySystem(Owner);
    UGameplayAbility* Ability = FindPlayingAbility(ASC, Mesh, Animation, Playback);
    if (Index != INDEX_NONE || !UCTHitLibrary::ShouldDetect(Owner) ||
        (!Ability && CTHitboxQuery::IsServer(Owner)))
    {
        return;
    }
    FCTHitPayload Payload;
    Payload.HitIndex = HitIndex;
    const auto* Provider = Cast<ICTHitPayloadProvider>(Ability);
    if (CTHitboxQuery::IsServer(Owner) && Provider)
    {
        if (!Provider->MakeHitPayload(*Ability->GetCurrentActorInfo(), HitIndex, Payload))
        {
            return;
        }
        Payload.SourceObject = Ability;
        Payload.HitIndex = HitIndex;
    }
    if (!CTHitboxQuery::IsServer(Owner))
    {
        Payload.SourceObject = Ability;
        ResolveHitData(Animation, HitIndex, Payload.HitData);
    }
    FGameplayTagContainer VisualTags = Tags;
    if (VisualTags.IsEmpty())
    {
        VisualTags.AddTag(CTGameplayTags::PartMainHand);
    }
    if (ASC && BoundASC != ASC)
    {
        if (auto* Previous = BoundASC.Get())
        {
            Previous->OnAbilityEnded.RemoveAll(this);
        }
        ASC->OnAbilityEnded.AddUObject(this, &ThisClass::OnAbilityEnded);
        BoundASC = ASC;
    }
    NotifyWindows.Add({Mesh, Animation, Notify, Ability, Playback, {}, VisualTags});
    SendVisualEvent(VisualTags, true);
    if (FindPlayingAbility(ASC, Mesh, Animation, Playback) != Ability)
    {
        return;
    }
    const FCTHitWindowHandle Handle = OpenWindow(Tags, Policy, Payload, Animation, Playback);
    if (auto* Binding = NotifyWindows.FindByPredicate([&](const FNotifyWindow& Item)
        { return Item.Mesh == Mesh && Item.Animation == Animation && Item.Notify == Notify && Item.Playback == Playback; }))
    {
        Binding->Handle = Handle;
    }
    else
    {
        EndWindow(Handle);
    }
    SetComponentTickEnabled(!Windows.IsEmpty() || !NotifyWindows.IsEmpty());
}

bool UCTHitboxComponent::ResolveHitData_Implementation(UAnimSequenceBase* Animation, int32 HitIndex, FCTHitData& Out) const
{
    auto* ASC = UCTHitLibrary::FindAbilitySystem(GetOwner());
    auto* Ability = ASC ? ASC->GetAnimatingAbility() : nullptr;
    if (Ability && Ability->IsActive() && ASC->GetCurrentMontage() == Animation)
    {
        if (const auto* Provider = Cast<ICTHitPayloadProvider>(Ability);
            Provider && Provider->MakeHitData(*Ability->GetCurrentActorInfo(), HitIndex, Out))
        {
            return true;
        }
    }
    const auto* Table = UCTGA_MeleeCombo::FindLoadedTable(GetOwner());
    if (Table)
    {
        for (const FName Name : Table->GetRowNames())
        {
            const auto* Row = Table->FindRow<FCTAttackRow>(Name, TEXT("Hit data"));
            if (UCTCombatAnimSet::ForActor<UAnimMontage>(GetOwner(), Row->AnimationTag) == Animation)
            {
                Out = Row->ComposeHit(HitIndex);
                return true;
            }
        }
    }
    Out = {};
    if (!bWarnedMissingHitData)
    {
        bWarnedMissingHitData = true;
        UE_LOG(LogTemp, Warning, TEXT("%s: no hit data for %s. Using default reaction."),
            *GetPathNameSafe(GetOwner()), *GetNameSafe(Animation));
    }
    return false;
}

void UCTHitboxComponent::NotifyAreaHit(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, int32 Playback,
    const FCTAreaQuery& Area, int32 HitIndex)
{
    AActor* Owner = GetOwner();
    if (!UCTHitLibrary::ShouldDetect(Owner))
    {
        return;
    }
    const auto* Ability = FindPlayingAbility(UCTHitLibrary::FindAbilitySystem(Owner), Mesh, Animation, Playback);
    const auto* Provider = Cast<ICTHitPayloadProvider>(Ability);
    FCTHitPayload Payload;
    Payload.HitIndex = HitIndex;
    if (CTHitboxQuery::IsServer(Owner))
    {
        if (!Provider || !Provider->MakeHitPayload(*Ability->GetCurrentActorInfo(), HitIndex, Payload))
        {
            return;
        }
    }
    else
    {
        ResolveHitData(Animation, HitIndex, Payload.HitData);
    }
    const FHitResult* Target = Payload.DamageSpec.IsValid() ? Payload.DamageSpec.Data->GetContext().GetHitResult() : nullptr;
    FTransform Center;
    if ((Area.Origin == ECTAreaOrigin::TargetLocation && !Target) ||
        !CTHitboxQuery::MakeAreaTransform(*Owner, Area, Target ? Target->ImpactPoint : FVector::ZeroVector, Center))
    {
        return;
    }
    auto* Reports = GetWorld()->GetSubsystem<UCTHitReports>();
    FCTReportSource Source;
    Source.Attacker = Owner;
    Source.Animation = Animation;
    Source.Payload = Payload;
    Source.Policy = Area.Policy;
    Source.Type = ECTHitSourceType::AreaHit;
    Source.Playback = Playback;
    Source.Location = Center.GetLocation();
    const uint64 Id = Reports->Register(MoveTemp(Source));
    if (Id && Area.Origin == ECTAreaOrigin::TargetLocation && !UCTHitLibrary::IsHostOnly())
    {
        if (auto* ASC = Cast<UCTAbilitySystemComponent>(UCTHitLibrary::FindAbilitySystem(Owner)))
        {
            ASC->MulticastTargetArea(Owner, Animation, HitIndex, Area, Center.GetLocation(), Center.Rotator(), Id);
        }
    }
    DetectNotifyArea(Animation, Playback, Area, Payload, Center, Id);
    Reports->Close(Id);
}

void UCTHitboxComponent::DetectRemoteTargetArea(UAnimSequenceBase* Animation, int32 HitIndex, const FCTAreaQuery& Area,
    const FTransform& Center, int64 SourceSerial)
{
    AActor* Owner = GetOwner();
    if (!UCTHitLibrary::ShouldDetect(Owner) || CTHitboxQuery::IsServer(Owner))
    {
        return;
    }
    auto* Mesh = CTHitboxQuery::FindMesh(Owner);
    auto* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    const auto* Instance = Anim ? Anim->GetActiveInstanceForMontage(Cast<UAnimMontage>(Animation)) : nullptr;
    FCTHitPayload Payload;
    Payload.HitIndex = HitIndex;
    ResolveHitData(Animation, HitIndex, Payload.HitData);
    DetectNotifyArea(Animation, Instance ? Instance->GetInstanceID() : INDEX_NONE, Area, Payload, Center, 0, SourceSerial);
}

void UCTHitboxComponent::DetectNotifyArea(UAnimSequenceBase* Animation, int32 Playback, const FCTAreaQuery& Area,
    const FCTHitPayload& Payload, const FTransform& Center, uint64 Source, int64 SourceSerial)
{
    AActor* Owner = GetOwner();
    auto* Reports = GetWorld()->GetSubsystem<UCTHitReports>();
    FCTHitReport Report;
    Report.SourceType = ECTHitSourceType::AreaHit;
    Report.HitIndex = Payload.HitIndex;
    Report.Animation = Animation;
    Report.SourceSerial = SourceSerial;
    FCTHitRecords Records;
    CTHitboxQuery::FindAreaHits(*GetWorld(), Owner, Owner, Center, TraceChannel, Area, [&](const FHitResult& Hit, float Falloff)
    {
        FCTHitContext Context{Owner, Hit.GetActor(), Hit, &Payload, 1, Falloff};
        Context.SourceLocation = Center.GetLocation();
        Context.AttackerMontageInstance = Playback;
        const auto Result = Reports->Confirm(Context, Area.Policy, Records, Payload.HitData, Report, Source, false);
        CTHitboxQuery::DebugResult(*GetWorld(), Hit, Result);
    });
}
