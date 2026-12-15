#include "Tests/GAEAutomationTypes.h"

#include "AbilitySystemComponent.h"
#include "Actions/GAEBuiltinActions.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Asset/GAEAbilityBlueprintFactory.h"
#include "Blueprint/GAEAbilityBlueprint.h"
#include "BlueprintEditorModes.h"
#include "BlueprintEditorSettings.h"
#include "BlueprintEditorTabs.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Framework/Application/SlateApplication.h"
#include "Graph/GAEGraphClipboard.h"
#include "Graph/GAEGraphNodeFactory.h"
#include "Graph/GAEStateMachineGraph.h"
#include "Graph/GAETransitionLayout.h"
#include "GraphEditor.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Notifies/GAEAnimNotify_GameplayEvent.h"
#include "SGraphNode.h"
#include "SGraphPanel.h"
#include "Transitions/GAEBuiltinTriggers.h"
#include "Transitions/GAEBuiltinConditions.h"
#include "Toolkit/GAEAbilityBlueprintEditor.h"

namespace
{
FGameplayTag TestMagnitudeTag() { return FGameplayTag::RequestGameplayTag(TEXT("GAE.StateMachine")); }
}

UGAEAutomationEffect::UGAEAutomationEffect()
{
    DurationPolicy = EGameplayEffectDurationType::Infinite;
}

UGAEAutomationTargetEffect::UGAEAutomationTargetEffect()
{
    FSetByCallerFloat Magnitude;
    Magnitude.DataTag = TestMagnitudeTag();
    FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
    Modifier.Attribute = UGAEAutomationAttributes::GetValueAttribute();
    Modifier.ModifierOp = EGameplayModOp::Additive;
    Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
}

void UGAEAutomationAction::OnEvent_Implementation(const FGAEExecutionContext& Context)
{
    if (const FGAEAbilityMessage* Payload = Context.Event.Payload.GetPtr<FGAEAbilityMessage>())
    {
        CastChecked<UGAEAutomationAbility>(Context.Ability)->ReceivedAmount = Payload->Magnitude;
    }
}

void UGAEAutomationAction::OnExit_Implementation(const FGAEExecutionContext& Context, EGAEExitReason Reason)
{
    UGAEAutomationAbility* Ability = CastChecked<UGAEAutomationAbility>(Context.Ability);
    ++Ability->ExitCalls;
    Ability->LastExit = Reason;
}

void UGAEAutomationAction::OnTick_Implementation(const FGAEExecutionContext& Context, float DeltaSeconds)
{
    ++CastChecked<UGAEAutomationAbility>(Context.Ability)->TickCalls;
}

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
using EScenario = UGAEAutomationAbility::EScenario;

FGameplayTag TestChannel() { return FGameplayTag::RequestGameplayTag(TEXT("GAE.StateMachine.StateEntered")); }
FGameplayTag ScopedTag() { return FGameplayTag::RequestGameplayTag(TEXT("GAE.StateMachine.StateExited")); }

struct FGAEAbilityFixture
{
    explicit FGAEAbilityFixture(bool bWithCharacter = false)
    {
        Game = NewObject<UGameInstance>(GEngine);
        Game->InitializeStandalone(MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("GAETest")));
        World = Game->GetWorld();
        Avatar = bWithCharacter ? World->SpawnActor<ACharacter>() : World->SpawnActor<APawn>();
        ASC = NewObject<UAbilitySystemComponent>(Avatar);
        ASC->RegisterComponent();
        ASC->InitAbilityActorInfo(Avatar, Avatar);
    }

    ~FGAEAbilityFixture()
    {
        ASC->CancelAllAbilities();
        Game->Shutdown();
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
        World->RemoveFromRoot();
    }

    UGAEAutomationAbility* Grant(UGAEStateMachineDefinition* Definition)
    {
        UGAEAutomationAbility* Ability = CastChecked<UGAEAutomationAbility>(Grant(UGAEAutomationAbility::StaticClass()));
        Ability->SetCompiledStateMachine(Definition);
        return Ability;
    }

    UGAEGameplayAbility* Grant(UClass* AbilityClass)
    {
        Handle = ASC->GiveAbility(FGameplayAbilitySpec(AbilityClass, 1));
        return CastChecked<UGAEGameplayAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
    }

    bool Activate() const { return ASC->TryActivateAbility(Handle); }

    UGameInstance* Game = nullptr;
    UWorld* World = nullptr;
    APawn* Avatar = nullptr;
    UAbilitySystemComponent* ASC = nullptr;
    FGameplayAbilitySpecHandle Handle;
};

void TickTimers(UWorld& World, float Seconds)
{
    ++GFrameCounter;
    World.GetTimerManager().Tick(Seconds);
}

UGAEStateMachineDefinition* BuildScenario(UObject* Outer, EScenario Scenario)
{
    FGAEStateMachineBuilder Builder(Outer);
    const int32 Initial = Builder.AddState(TEXT("Initial"));
    Builder.SetEntry(Initial);
    if (Scenario == EScenario::Loop)
    {
        const int32 Other = Builder.AddState(TEXT("Other"));
        Builder.AddTrigger<UGAETrigger_TimeElapsed>(Builder.AddTransition(Initial, Other))->Seconds = 0;
        Builder.AddTrigger<UGAETrigger_TimeElapsed>(Builder.AddTransition(Other, Initial))->Seconds = 0;
        return Builder.Build();
    }

    if (Scenario == EScenario::Priority)
    {
        const int32 Low = Builder.AddState(TEXT("Low"));
        const int32 High = Builder.AddState(TEXT("High"));
        const int32 Equal = Builder.AddState(TEXT("Equal"));
        Builder.AddTrigger<UGAETrigger_Input>(Builder.AddTransition(Initial, Low, 1));
        Builder.AddTrigger<UGAETrigger_Input>(Builder.AddTransition(INDEX_NONE, High, 5));
        Builder.AddTrigger<UGAETrigger_Input>(Builder.AddTransition(Initial, Equal, 5));
        return Builder.Build();
    }

    UGAEAutomationAction* Probe = Builder.AddAction<UGAEAutomationAction>(Initial);
    if (Scenario == EScenario::Cleanup)
    {
        Builder.AddAction<UGAEAction_AddLooseTags>(Initial)->Tags.AddTag(ScopedTag());
        Builder.AddAction<UGAEAction_ApplyGameplayEffect>(Initial)->Effect = UGAEAutomationEffect::StaticClass();
        Builder.AddAction<UGAEAction_Wait>(Initial)->Duration.Constant = 20;
        const int32 Exit = Builder.AddExit(TEXT("Exit"));
        Builder.AddTrigger<UGAETrigger_Input>(Builder.AddTransition(Initial, Exit));
    }
    if (Scenario == EScenario::Timer)
    {
        const int32 Exit = Builder.AddExit(TEXT("Exit"));
        Builder.AddTrigger<UGAETrigger_TimeElapsed>(Builder.AddTransition(Initial, Exit))->Seconds = 0.02f;
    }
    if (Scenario == EScenario::GlobalTimer)
    {
        const int32 Other = Builder.AddState(TEXT("Other"));
        const int32 Exit = Builder.AddExit(TEXT("Exit"));
        Builder.AddTrigger<UGAETrigger_Input>(Builder.AddTransition(Initial, Other));
        Builder.AddTrigger<UGAETrigger_TimeElapsed>(Builder.AddTransition(INDEX_NONE, Exit))->Seconds = 0.5f;
    }
    if (Scenario == EScenario::Tick)
    {
        Probe->bTick = true;
        Builder.Transition(Builder.AddTransition(Initial, Builder.AddExit(TEXT("Exit")))).bTick = true;
    }
    if (Scenario == EScenario::Message)
    {
        Probe->Events.Add({EGAEEventSource::GameplayMessage, TestChannel()});
        UGAEAction_BroadcastGameplayMessage* Broadcast = Builder.AddAction<UGAEAction_BroadcastGameplayMessage>(Initial);
        Broadcast->Channel = TestChannel();
        Broadcast->Message.InitializeAs<FGAEAbilityMessage>().Magnitude = 37.5f;
        UGAETrigger_GameplayMessage* Trigger = Builder.AddTrigger<UGAETrigger_GameplayMessage>(
            Builder.AddTransition(Initial, Builder.AddState(TEXT("Matched"))));
        Trigger->Channel = TestChannel();
        Trigger->MessageType = FGAEAbilityMessage::StaticStruct();
        Trigger->Filter = EGAEMessageFilter::Instigator;
    }
    return Builder.Build();
}

template<typename T>
T* AddGraphNode(UEdGraph& Graph)
{
    FGraphNodeCreator<T> Creator(Graph);
    T* Node = Creator.CreateNode();
    Creator.Finalize();
    return Node;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEConditionTest, "GameplayAbilityExtension.Runtime.ConditionExpression",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEConditionTest::RunTest(const FString& Parameters)
{
    FGAEConditionExpression Expression;
    FGAEExecutionContext Context;
    TestTrue(TEXT("Empty expression"), Expression.Evaluate(Context));
    UGAEAutomationCondition* A = NewObject<UGAEAutomationCondition>();
    UGAEAutomationCondition* B = NewObject<UGAEAutomationCondition>();
    UGAEAutomationCondition* C = NewObject<UGAEAutomationCondition>();
    B->bResult = true;
    Expression.Rows = {{A, EGAEOperand::And, 0, false}, {B, EGAEOperand::And, 1, false}, {C, EGAEOperand::Or, 1, true}};
    TestFalse(TEXT("False AND group"), Expression.Evaluate(Context));
    TestEqual(TEXT("Short-circuit first operand inside group"), B->Evaluations, 0);
    TestEqual(TEXT("Short-circuit last operand inside group"), C->Evaluations, 0);
    A->bResult = true;
    TestTrue(TEXT("True AND (true OR NOT false)"), Expression.Evaluate(Context));
    TestEqual(TEXT("Short-circuit OR"), C->Evaluations, 0);

    B->bResult = false;
    TestTrue(TEXT("Inverted final operand"), Expression.Evaluate(Context));
    TestEqual(TEXT("Evaluates a needed operand"), C->Evaluations, 1);
    Expression.Rows[1].Indent = 40;
    TestTrue(TEXT("Illegal indentation normalizes"), Expression.Normalize());
    TestEqual(TEXT("Cannot skip group levels"), Expression.Rows[1].Indent, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEPriorityTest, "GameplayAbilityExtension.Runtime.PriorityAndTieBreak",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEPriorityTest::RunTest(const FString& Parameters)
{
    FGAEAbilityFixture Fixture;
    UGAEAutomationAbility* Ability = Fixture.Grant(BuildScenario(Fixture.Avatar, EScenario::Priority));
    TestTrue(TEXT("Builder ability activates"), Fixture.Activate());
    Ability->InputPressed(Fixture.Handle, Ability->GetCurrentActorInfo(), Ability->GetCurrentActivationInfo());
    TestEqual(TEXT("Any State and local compete by priority and authored order"), Ability->GetCurrentStateName(), FName(TEXT("High")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAELoopTest, "GameplayAbilityExtension.Runtime.TransitionLimit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAELoopTest::RunTest(const FString& Parameters)
{
    FGAEAbilityFixture Fixture;
    UGAEAutomationAbility* Ability = Fixture.Grant(BuildScenario(Fixture.Avatar, EScenario::Loop));
    AddExpectedError(TEXT("reached the transition limit"), EAutomationExpectedErrorFlags::Contains, 1);
    Fixture.Activate();
    TestFalse(TEXT("Zero-delay loop stops"), Ability->IsActive());
    TestEqual(TEXT("Loop stop reports failure"), Ability->GetLastStateMachineResult(), EGAEResult::Failed);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAECleanupTest, "GameplayAbilityExtension.Runtime.CancelCleanup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAECleanupTest::RunTest(const FString& Parameters)
{
    FGAEAbilityFixture Fixture;
    UGAEAutomationAbility* Ability = Fixture.Grant(BuildScenario(Fixture.Avatar, EScenario::Cleanup));
    TestTrue(TEXT("Cleanup ability activates"), Fixture.Activate());
    TestTrue(TEXT("Scoped tag applied"), Fixture.ASC->HasMatchingGameplayTag(ScopedTag()));
    TestEqual(TEXT("Scoped effect applied"), Fixture.ASC->GetActiveEffects(FGameplayEffectQuery()).Num(), 1);

    Ability->OnGameplayAbilityCancelled.AddLambda([Ability, Handle = Fixture.Handle]()
    {
        Ability->InputPressed(Handle, Ability->GetCurrentActorInfo(), Ability->GetCurrentActivationInfo());
    });
    Fixture.ASC->CancelAbilityHandle(Fixture.Handle);
    TestFalse(TEXT("Cancelled ability is inactive"), Ability->IsActive());
    TestFalse(TEXT("Scoped tag removed"), Fixture.ASC->HasMatchingGameplayTag(ScopedTag()));
    TestEqual(TEXT("Scoped effect removed"), Fixture.ASC->GetActiveEffects(FGameplayEffectQuery()).Num(), 0);
    TestEqual(TEXT("OnExit runs once"), Ability->ExitCalls, 1);
    TestEqual(TEXT("OnExit sees cancellation"), Ability->LastExit, EGAEExitReason::Cancelled);
    TickTimers(*Fixture.World, 21.0f);
    TestEqual(TEXT("Wait task cannot re-enter after cancellation"), Ability->ExitCalls, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEMessageTest, "GameplayAbilityExtension.Runtime.QueuedMessagePayload",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEMessageTest::RunTest(const FString& Parameters)
{
    FGAEAbilityFixture Fixture;
    UGAEAutomationAbility* Ability = Fixture.Grant(BuildScenario(Fixture.Avatar, EScenario::Message));
    TestTrue(TEXT("Router available"), UGameplayMessageSubsystem::HasInstance(Ability));
    TestTrue(TEXT("Message ability activates"), Fixture.Activate());
    TestEqual(TEXT("Reads payload queued during OnEnter after the callback returns"), Ability->ReceivedAmount, 37.5);
    TestEqual(TEXT("Type and instigator match"), Ability->GetCurrentStateName(), FName(TEXT("Matched")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAETimerTest, "GameplayAbilityExtension.Runtime.TimerAndTick",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAETimerTest::RunTest(const FString& Parameters)
{
    FGAEAbilityFixture Fixture;
    UGAEAutomationAbility* TimerAbility = Fixture.Grant(BuildScenario(Fixture.Avatar, EScenario::Timer));
    TestTrue(TEXT("Timer ability activates"), Fixture.Activate());
    TickTimers(*Fixture.World, 0.1f);
    TickTimers(*Fixture.World, 0.1f);
    TestEqual(TEXT("Delayed transition reaches Exit"), TimerAbility->GetLastStateMachineResult(), EGAEResult::Succeeded);
    UGAEAutomationAbility* TickAbility = Fixture.Grant(BuildScenario(Fixture.Avatar, EScenario::Tick));
    TestTrue(TEXT("Tick ability activates"), Fixture.Activate());
    Fixture.ASC->TickComponent(0.1f, LEVELTICK_All, nullptr);
    TestEqual(TEXT("Tick Action runs"), TickAbility->TickCalls, 1);
    TestEqual(TEXT("Tick transition reaches Exit"), TickAbility->GetLastStateMachineResult(), EGAEResult::Succeeded);
    UGAEAutomationAbility* GlobalAbility = Fixture.Grant(BuildScenario(Fixture.Avatar, EScenario::GlobalTimer));
    TestTrue(TEXT("Any State timer ability activates"), Fixture.Activate());
    TickTimers(*Fixture.World, 0.3f);
    GlobalAbility->InputPressed(Fixture.Handle, GlobalAbility->GetCurrentActorInfo(), GlobalAbility->GetCurrentActivationInfo());
    TestEqual(TEXT("State changes while waiting for Any State timer"), GlobalAbility->GetCurrentStateName(), FName(TEXT("Other")));
    TickTimers(*Fixture.World, 0.25f);
    TestEqual(TEXT("Any State timer remains armed through the local state change"), GlobalAbility->GetLastStateMachineResult(), EGAEResult::Succeeded);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAETargetEffectTest, "GameplayAbilityExtension.Runtime.EventTargetEffects",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAETargetEffectTest::RunTest(const FString& Parameters)
{
    FGAEAbilityFixture Fixture;
    const FGameplayAttribute Attribute = UGAEAutomationAttributes::GetValueAttribute();
    auto AddAttributes = [](UAbilitySystemComponent* ASC)
    {
        ASC->AddAttributeSetSubobject(NewObject<UGAEAutomationAttributes>(ASC->GetOwner()));
    };
    AddAttributes(Fixture.ASC);
    auto MakeTarget = [&]()
    {
        AActor* Target = Fixture.World->SpawnActor<AActor>();
        UAbilitySystemComponent* ASC = NewObject<UAbilitySystemComponent>(Target);
        ASC->RegisterComponent();
        ASC->InitAbilityActorInfo(Target, Target);
        AddAttributes(ASC);
        return ASC;
    };
    UAbilitySystemComponent* First = MakeTarget();
    UAbilitySystemComponent* Second = MakeTarget();

    FGAEStateMachineBuilder Builder(Fixture.Avatar);
    const int32 Wait = Builder.AddState(TEXT("WaitForHit"));
    const int32 Hit = Builder.AddState(TEXT("Hit"));
    Builder.SetEntry(Wait);
    Builder.AddTrigger<UGAETrigger_GameplayEvent>(Builder.AddTransition(Wait, Hit))->Tag = TestChannel();
    auto* Apply = Builder.AddAction<UGAEAction_ApplyGameplayEffectsToEventTargets>(Hit);
    Apply->Effects = {UGAEAutomationTargetEffect::StaticClass(), UGAEAutomationEffect::StaticClass()};
    Apply->SetByCaller.Add(TestMagnitudeTag(), {EGAEValueSource::EventPayload, 0, TEXT("EventMagnitude")});
    UGAEAutomationAbility* Ability = Fixture.Grant(Builder.Build());

    FGameplayEventData Event;
    Event.EventTag = TestChannel();
    Event.EventMagnitude = -17.f;
    TestTrue(TEXT("Ability activates without a stored target"), Fixture.Activate());
    Fixture.ASC->HandleGameplayEvent(Event.EventTag, &Event);
    TestEqual(TEXT("Missing TargetData fails"), Ability->GetStateMachineInstance().GetActionResult(Apply->Id), EGAEResult::Failed);
    Fixture.ASC->CancelAbilityHandle(Fixture.Handle);

    auto* Targets = new FGameplayAbilityTargetData_ActorArray();
    Targets->TargetActorArray = {First->GetOwner(), Second->GetOwner(), Fixture.World->SpawnActor<AActor>()};
    Event.TargetData.Add(Targets);
    TestTrue(TEXT("Ability reactivates"), Fixture.Activate());
    Fixture.ASC->HandleGameplayEvent(Event.EventTag, &Event);
    TestEqual(TEXT("Applies on entry using the transition event"), Ability->GetStateMachineInstance().GetActionResult(Apply->Id), EGAEResult::Succeeded);
    TestEqual(TEXT("First target receives SetByCaller modifier"), First->GetNumericAttribute(Attribute), 83.f);
    TestEqual(TEXT("Second target receives SetByCaller modifier"), Second->GetNumericAttribute(Attribute), 83.f);
    TestEqual(TEXT("Source is not an implicit target"), Fixture.ASC->GetNumericAttribute(Attribute), 100.f);
    TestEqual(TEXT("Second effect is also active"), First->GetActiveEffects(FGameplayEffectQuery()).Num(), 1);
    Fixture.ASC->CancelAbilityHandle(Fixture.Handle);

    FGAEStateMachineBuilder EventBuilder(Fixture.Avatar);
    const int32 Listen = EventBuilder.AddState(TEXT("Listen"));
    EventBuilder.SetEntry(Listen);
    auto* ApplyOnEvent = EventBuilder.AddAction<UGAEAction_ApplyGameplayEffectsToEventTargets>(Listen);
    ApplyOnEvent->Timing = EGAEActionTiming::OnEvent;
    ApplyOnEvent->Effects = {UGAEAutomationTargetEffect::StaticClass()};
    ApplyOnEvent->Events.Add({EGAEEventSource::GameplayEvent, TestChannel()});
    ApplyOnEvent->SetByCaller = Apply->SetByCaller;
    Ability = Fixture.Grant(EventBuilder.Build());
    TestTrue(TEXT("Event-driven ability activates"), Fixture.Activate());
    TestEqual(TEXT("Waits for an event before applying"), First->GetNumericAttribute(Attribute), 83.f);
    Fixture.ASC->HandleGameplayEvent(Event.EventTag, &Event);
    Fixture.ASC->HandleGameplayEvent(Event.EventTag, &Event);
    TestEqual(TEXT("Applies each event while the state remains active"), First->GetNumericAttribute(Attribute), 49.f);
    TestEqual(TEXT("Event-driven application succeeds"), Ability->GetStateMachineInstance().GetActionResult(ApplyOnEvent->Id), EGAEResult::Succeeded);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEAttributeTriggerTest, "GameplayAbilityExtension.Runtime.AttributeChangedTrigger",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEAttributeTriggerTest::RunTest(const FString& Parameters)
{
    FGAEAbilityFixture Fixture;
    Fixture.ASC->AddAttributeSetSubobject(NewObject<UGAEAutomationAttributes>(Fixture.Avatar));
    const FGameplayAttribute Value = UGAEAutomationAttributes::GetValueAttribute();
    const FGameplayAttribute Other = UGAEAutomationAttributes::GetOtherAttribute();
    auto IsBound = [&](FGameplayAttribute Attribute)
    {
        return Fixture.ASC->GetGameplayAttributeValueChangeDelegate(Attribute).IsBound();
    };

    FGAEStateMachineBuilder Builder(Fixture.Avatar);
    const int32 Guard = Builder.AddState(TEXT("Guard"));
    const int32 Empty = Builder.AddState(TEXT("Empty"));
    Builder.SetEntry(Guard);
    const int32 Exhausted = Builder.AddTransition(Guard, Empty, 1);
    Builder.AddTrigger<UGAETrigger_AttributeChanged>(Exhausted)->Attribute = Value;
    auto* Compare = NewObject<UGAECondition_Compare>();
    Compare->Left = {EGAEValueSource::EventPayload, 0, TEXT("NewValue")};
    Compare->Comparison = EGAEComparison::LessOrEqual;
    Builder.Transition(Exhausted).Conditions.Rows.Add({Compare});
    const int32 Any = Builder.AddTransition(INDEX_NONE, Empty);
    Builder.AddTrigger<UGAETrigger_AttributeChanged>(Any)->Attribute = Value;
    auto* Never = NewObject<UGAEAutomationCondition>();
    Builder.Transition(Any).Conditions.Rows.Add({Never});
    Builder.AddTrigger<UGAETrigger_AttributeChanged>(Builder.AddTransition(Guard, Empty))->Attribute = Other;

    UGAEAutomationAbility* Ability = Fixture.Grant(Builder.Build());
    TestFalse(TEXT("No listener before activation"), IsBound(Value));
    TestTrue(TEXT("Ability activates"), Fixture.Activate());
    TestTrue(TEXT("State listener is bound"), IsBound(Other));
    Fixture.ASC->SetNumericAttributeBase(Value, 40.f);
    TestEqual(TEXT("Positive value does not leave Guard"), Ability->GetCurrentStateIndex(), Guard);
    Fixture.ASC->SetNumericAttributeBase(Value, 0.f);
    TestEqual(TEXT("Attribute crossing threshold leaves Guard"), Ability->GetCurrentStateIndex(), Empty);
    TArray<FGAEAttributeChangedPayload> Changes;
    for (const FGAEEvent& Event : Ability->GetStateMachineInstance().DebugEvents)
    {
        if (const auto* Change = Event.Payload.GetPtr<FGAEAttributeChangedPayload>())
        {
            Changes.Add(*Change);
        }
    }
    if (TestEqual(TEXT("Global and local interests deliver one event per change"), Changes.Num(), 2))
    {
        TestEqual(TEXT("Payload retains old value"), Changes[1].OldValue, 40.f);
        TestEqual(TEXT("Payload retains new value"), Changes[1].NewValue, 0.f);
    }
    TestFalse(TEXT("State listener is removed on transition"), IsBound(Other));
    TestTrue(TEXT("Any State listener survives the transition"), IsBound(Value));
    Fixture.ASC->CancelAbilityHandle(Fixture.Handle);
    TestFalse(TEXT("Any State listener is removed on cancel"), IsBound(Value));
    TestTrue(TEXT("Ability reactivates"), Fixture.Activate());
    TestTrue(TEXT("State listener is rebound"), IsBound(Other));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEMontageIntegrationTest, "GameplayAbilityExtension.Runtime.MontageActionsAndNotifies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEMontageIntegrationTest::RunTest(const FString& Parameters)
{
    FGAEAbilityFixture Fixture(true);
    ACharacter* Character = CastChecked<ACharacter>(Fixture.Avatar);
    USkeletalMeshComponent* Mesh = Character->GetMesh();
    USkeletalMesh* Cube = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
    if (!TestNotNull(TEXT("Engine test mesh"), Cube))
    {
        return false;
    }
    Mesh->SetSkeletalMesh(Cube);
    Mesh->SetAnimInstanceClass(UAnimInstance::StaticClass());
    Fixture.ASC->RefreshAbilityActorInfo();
    UAnimInstance* Anim = Mesh->GetAnimInstance();
    if (!TestNotNull(TEXT("Character has an animation instance"), Anim))
    {
        return false;
    }

    UAnimMontage* Montage = NewObject<UAnimMontage>(Fixture.Avatar);
    Montage->SetSkeleton(Cube->GetSkeleton());
    Montage->SetCompositeLength(2.f);
    Montage->AddAnimCompositeSection(TEXT("First"), 0.f);
    const int32 Next = Montage->AddAnimCompositeSection(TEXT("Next"), 1.f);
    auto* Notify = NewObject<UGAEAnimNotify_GameplayEvent>();
    Notify->EventTag = TestMagnitudeTag();
    Notify->Magnitude = 1.5f;
    auto* Window = NewObject<UGAEAnimNotifyState_GameplayEvent>();
    Window->BeginTag = TestChannel();
    Window->EndTag = ScopedTag();
    const FAnimNotifyEventReference NotifyRef;

    FGAEStateMachineBuilder Builder(Fixture.Avatar);
    const int32 Play = Builder.AddState(TEXT("Play"));
    Builder.SetEntry(Play);
    auto* Action = Builder.AddAction<UGAEAction_PlayMontage>(Play);
    Action->Montage = Montage;
    Action->StartTimeSeconds = 0.2f;
    Action->AnimRootMotionTranslationScale = 0.5f;
    auto AddControl = [&](EGAEMontageCommand Command, FGameplayTag Tag)
    {
        auto* Control = Builder.AddAction<UGAEAction_ControlMontage>(Play);
        Control->Timing = EGAEActionTiming::OnEvent;
        Control->Command = Command;
        Control->Events.Add({EGAEEventSource::GameplayEvent, Tag});
        return Control;
    };
    auto* SetNext = AddControl(EGAEMontageCommand::SetNextSection, Window->BeginTag);
    SetNext->FromSection = TEXT("First");
    SetNext->Section = TEXT("Next");
    AddControl(EGAEMontageCommand::JumpToSection, Window->EndTag)->Section = TEXT("Next");
    AddControl(EGAEMontageCommand::SetPlayRate, Notify->EventTag)->PlayRate =
        {EGAEValueSource::EventPayload, 0, TEXT("EventMagnitude")};

    UGAEAutomationAbility* Ability = Fixture.Grant(Builder.Build());
    TestTrue(TEXT("Montage ability activates"), Fixture.Activate());
    if (!TestTrue(TEXT("Native montage is playing"), Anim->Montage_IsPlaying(Montage)))
    {
        return false;
    }
    TestEqual(TEXT("Start time is passed to the montage"), Anim->Montage_GetPosition(Montage), 0.2f);
    TestEqual(TEXT("Root motion scale is applied"), Character->GetAnimRootMotionTranslationScale(), 0.5f);
    Window->NotifyBegin(Mesh, Montage, 0.5f, NotifyRef);
    TestEqual(TEXT("Window begin links the next section"), Anim->Montage_GetNextSectionID(Montage, 0), Next);
    Window->NotifyEnd(Mesh, Montage, NotifyRef);
    TestEqual(TEXT("Window end jumps to the next section"), Anim->Montage_GetCurrentSection(Montage), FName(TEXT("Next")));
    Notify->Notify(Mesh, Montage, NotifyRef);
    TestEqual(TEXT("Single Notify supplies play rate"), Anim->Montage_GetPlayRate(Montage), 1.5f);
    Fixture.ASC->CancelAbilityHandle(Fixture.Handle);
    TestFalse(TEXT("Cancel stops the montage"), Anim->Montage_IsPlaying(Montage));
    TestEqual(TEXT("Cancel resets root motion scale"), Character->GetAnimRootMotionTranslationScale(), 1.f);

    auto Advance = [&](float Delta)
    {
        Mesh->TickAnimation(Delta, false);
        Mesh->ConditionallyDispatchQueuedAnimEvents();
    };
    for (const EGAEMontageCompletion Completion : {EGAEMontageCompletion::Completed, EGAEMontageCompletion::BlendOut})
    {
        Action->Completion = Completion;
        Action->StartSection = TEXT("Next");
        UGAEAutomationAbility* Playback = Fixture.Grant(Builder.Build());
        TestTrue(TEXT("Starts another montage after cancellation"), Fixture.Activate());
        TestEqual(TEXT("Start section overrides offset"), Anim->Montage_GetCurrentSection(Montage), FName(TEXT("Next")));
        for (int32 Index = 0; Index < 9; ++Index)
        {
            Advance(0.1f);
        }
        TestEqual(TEXT("Result during normal blend-out"), Playback->GetStateMachineInstance().GetActionResult(Action->Id),
            Completion == EGAEMontageCompletion::BlendOut ? EGAEResult::Succeeded : EGAEResult::Any);
        Advance(0.5f);
        TestEqual(TEXT("Both modes succeed by montage end"), Playback->GetStateMachineInstance().GetActionResult(Action->Id),
            EGAEResult::Succeeded);
        Fixture.ASC->CancelAbilityHandle(Fixture.Handle);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEBlueprintTest, "GameplayAbilityExtension.Editor.BlueprintCompileAndRun",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEBlueprintTest::RunTest(const FString& Parameters)
{
    const TStrongObjectPtr<UGAEAbilityBlueprintFactory> Factory(NewObject<UGAEAbilityBlueprintFactory>());
    UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/GAE_Test_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    UGAEAbilityBlueprint* Blueprint = CastChecked<UGAEAbilityBlueprint>(Factory->FactoryCreateNew(
        UGAEAbilityBlueprint::StaticClass(), Package, TEXT("GAETest"), RF_Transient, nullptr, GWarn));
    UGAEStateMachineGraph& Graph = *CastChecked<UGAEStateMachineGraph>(Blueprint->StateMachineGraph);
    UGAEGraphNode_Entry* Entry = CastChecked<UGAEGraphNode_Entry>(Graph.Nodes[0]);
    UGAEGraphNode_State* First = AddGraphNode<UGAEGraphNode_State>(Graph);
    First->State.Name = TEXT("First");
    First->State.Id = First->NodeGuid;
    UGAEGraphNode_State* Second = AddGraphNode<UGAEGraphNode_State>(Graph);
    Second->State.Name = TEXT("Second");
    Second->State.Id = Second->NodeGuid;
    UGAEGraphNode_Exit* Exit = AddGraphNode<UGAEGraphNode_Exit>(Graph);
    const UEdGraphSchema* Schema = Graph.GetSchema();
    TestTrue(TEXT("Entry to State connection"), Schema->TryCreateConnection(Entry->Output(), First->Input()));
    TestTrue(TEXT("State to State creates Transition"), Schema->TryCreateConnection(First->Output(), Second->Input()));
    TestTrue(TEXT("State to Exit creates Transition"), Schema->TryCreateConnection(Second->Output(), Exit->Input()));

    for (UEdGraphNode* Node : Graph.Nodes)
    {
        if (UGAEGraphNode_Transition* Transition = Cast<UGAEGraphNode_Transition>(Node))
        {
            UGAETrigger_TimeElapsed* Trigger = NewObject<UGAETrigger_TimeElapsed>(Transition);
            Trigger->Seconds = 0;
            Transition->Transition.Triggers.Add(Trigger);
        }
    }
    FCompilerResultsLog CompileLog;
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &CompileLog);
    TestEqual(TEXT("Blueprint compilation errors"), CompileLog.NumErrors, 0);
    auto* Defaults = Blueprint->GeneratedClass->GetDefaultObject<UGAEGameplayAbility>();
    const UGAEStateMachineDefinition* Definition = Defaults->GetStateMachineDefinition();
    if (!TestNotNull(TEXT("Generated CDO has a compiled Definition"), Definition))
    {
        return false;
    }
    TestEqual(TEXT("Compiled Definition outer"), Definition->GetOuter(), static_cast<UObject*>(Defaults));
    TestEqual(TEXT("Compiled transition count"), Definition->Transitions.Num(), 2);
    TestEqual(TEXT("Compiled trigger type"), Definition->Transitions[0].Triggers[0]->GetClass(), UGAETrigger_TimeElapsed::StaticClass());

    FGAEAbilityFixture Fixture;
    UGAEGameplayAbility* Ability = Fixture.Grant(Blueprint->GeneratedClass);
    TestTrue(TEXT("Compiled Blueprint activates"), Fixture.Activate());
    TestEqual(TEXT("Compiled Blueprint reaches Exit"), Ability->GetLastStateMachineResult(), EGAEResult::Succeeded);

    Factory->ParentClass = Blueprint->GeneratedClass;
    UGAEAbilityBlueprint* Child = CastChecked<UGAEAbilityBlueprint>(Factory->FactoryCreateNew(
        UGAEAbilityBlueprint::StaticClass(), Package, TEXT("GAEChildTest"), RF_Transient, nullptr, GWarn));
    const UGAEGameplayAbility* ChildDefaults = Child->GeneratedClass->GetDefaultObject<UGAEGameplayAbility>();
    TestTrue(TEXT("Child uses parent graph by default"), Child->GetEffectiveStateMachineGraph() == &Graph);
    TestNotNull(TEXT("Child CDO inherits a Definition"), ChildDefaults->GetStateMachineDefinition());

    Child->StateMachineGraph = DuplicateObject<UEdGraph>(&Graph, Child);
    Child->bOverrideStateMachine = true;
    for (UEdGraphNode* Node : Child->StateMachineGraph->Nodes)
    {
        if (auto* ChildExit = Cast<UGAEGraphNode_Exit>(Node))
        {
            ChildExit->bSucceeded = false;
        }
    }
    FCompilerResultsLog OverrideLog;
    FKismetEditorUtilities::CompileBlueprint(Child, EBlueprintCompileOptions::SkipGarbageCollection, &OverrideLog);
    TestEqual(TEXT("Override compiles without errors"), OverrideLog.NumErrors, 0);
    const auto* ChildDefinition = Child->GeneratedClass->GetDefaultObject<UGAEGameplayAbility>()->GetStateMachineDefinition();
    if (TestNotNull(TEXT("Overridden child Definition"), ChildDefinition))
    {
        TestEqual(TEXT("Child override has its own Exit result"), ChildDefinition->States.Last().ExitResult, EGAEResult::Failed);
    }
    Child->bOverrideStateMachine = false;
    FCompilerResultsLog ReinheritLog;
    FKismetEditorUtilities::CompileBlueprint(Child, EBlueprintCompileOptions::SkipGarbageCollection, &ReinheritLog);
    const auto* Reinherited = Child->GeneratedClass->GetDefaultObject<UGAEGameplayAbility>()->GetStateMachineDefinition();
    if (TestNotNull(TEXT("Reinherited child Definition"), Reinherited))
    {
        TestEqual(TEXT("Disabling override restores parent's Exit result"), Reinherited->States.Last().ExitResult, EGAEResult::Succeeded);
    }

    First->DestroyNode();
    TestFalse(TEXT("Deleting a State removes its transition node"), Graph.Nodes.ContainsByPredicate([First](const UEdGraphNode* Node)
    {
        const UGAEGraphNode_Transition* Transition = Cast<UGAEGraphNode_Transition>(Node);
        return Transition && (!Transition->Source() || Transition->Source() == First);
    }));
    FCompilerResultsLog InvalidLog;
    AddExpectedError(TEXT("Entry must connect to exactly one State"), EAutomationExpectedErrorFlags::Contains, 0);
    FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection, &InvalidLog);
    TestTrue(TEXT("Missing Entry link reports a compiler error"), InvalidLog.NumErrors > 0);
    TestEqual(TEXT("Invalid Blueprint reports error status"), Blueprint->Status.GetValue(), BS_Error);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEToolkitTest, "GameplayAbilityExtension.Editor.AssetToolkitModes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEToolkitTest::RunTest(const FString& Parameters)
{
    const auto Factory = TStrongObjectPtr<UGAEAbilityBlueprintFactory>(NewObject<UGAEAbilityBlueprintFactory>());
    UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/GAE_Toolkit_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    UGAEAbilityBlueprint* Blueprint = CastChecked<UGAEAbilityBlueprint>(Factory->FactoryCreateNew(
        UGAEAbilityBlueprint::StaticClass(), Package, TEXT("GAEToolkitTest"), RF_Transient, nullptr, GWarn));
    const TSharedRef<FGAEAbilityBlueprintEditor> Toolkit = MakeShared<FGAEAbilityBlueprintEditor>();
    Toolkit->InitBlueprintEditor(EToolkitMode::Standalone, nullptr, {Blueprint}, false);
    TestEqual(TEXT("Asset opens in the State Machine mode"), Toolkit->GetCurrentMode(), FGAEAbilityBlueprintEditor::StateMachineMode);
    TestTrue(TEXT("State Machine graph tab created"), Toolkit->GetTabManager()->FindExistingLiveTab(FGAEAbilityBlueprintEditor::MachineGraphTab).IsValid());
    TestTrue(TEXT("Action list tab created"), Toolkit->GetTabManager()->FindExistingLiveTab(FGAEAbilityBlueprintEditor::ActionsTab).IsValid());
    TestTrue(TEXT("State machine Details tab created"), Toolkit->GetTabManager()->FindExistingLiveTab(FGAEAbilityBlueprintEditor::MachineDetailsTab).IsValid());
    Toolkit->SetCurrentMode(FBlueprintEditorApplicationModes::StandardBlueprintEditorMode);
    TestEqual(TEXT("Switching to the Graph mode works"), Toolkit->GetCurrentMode(), FBlueprintEditorApplicationModes::StandardBlueprintEditorMode);
    Toolkit->SetCurrentMode(FGAEAbilityBlueprintEditor::StateMachineMode);
    TestTrue(TEXT("State Machine mode can be reopened"), Toolkit->GetTabManager()->FindExistingLiveTab(FGAEAbilityBlueprintEditor::MachineGraphTab).IsValid());
    Toolkit->CloseWindow(EAssetEditorCloseReason::AssetEditorHostClosed);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEGraphPresentationTest, "GameplayAbilityExtension.Editor.TransitionMarkers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEGraphPresentationTest::RunTest(const FString& Parameters)
{
    UGAEAbilityBlueprint* Blueprint = NewObject<UGAEAbilityBlueprint>();
    UGAEStateMachineGraph* Graph = UGAEStateMachineGraph::Create(*Blueprint);
    UGAEGraphNode_State* First = AddGraphNode<UGAEGraphNode_State>(*Graph);
    UGAEGraphNode_State* Second = AddGraphNode<UGAEGraphNode_State>(*Graph);
    const UEdGraphSchema* Schema = Graph->GetSchema();
    Schema->TryCreateConnection(First->Output(), Second->Input());
    Schema->TryCreateConnection(First->Output(), Second->Input());
    Schema->TryCreateConnection(Second->Output(), First->Input());
    Schema->TryCreateConnection(First->Output(), First->Input());

    TArray<UGAEGraphNode_Transition*> Edges;
    for (UEdGraphNode* Node : Graph->Nodes)
    {
        if (UGAEGraphNode_Transition* Edge = Cast<UGAEGraphNode_Transition>(Node))
        {
            Edges.Add(Edge);
        }
    }
    if (!TestEqual(TEXT("Transitions exist for parallel, reverse and self links"), Edges.Num(), 4))
    {
        return false;
    }

    const FBox2f Left(FVector2f(0, 0), FVector2f(100, 48));
    const FBox2f Right(FVector2f(240, 0), FVector2f(340, 48));
    const FGAETransitionLayout Forward = FGAETransitionLayout::Between(Edges[0], Left, Right);
    const FGAETransitionLayout Parallel = FGAETransitionLayout::Between(Edges[1], Left, Right);
    const FGAETransitionLayout Reverse = FGAETransitionLayout::Between(Edges[2], Right, Left);
    const FGAETransitionLayout Loop = FGAETransitionLayout::Between(Edges[3], Left, Left);
    TestEqual(TEXT("Wire starts at the source card edge"), Forward.Path[0].X, Left.Max.X);
    TestEqual(TEXT("Arrow ends at the target card edge"), Forward.Path.Last().X, Right.Min.X);
    TestTrue(TEXT("Parallel markers have independent hit targets"), FVector2f::Distance(Forward.MarkerCenter, Parallel.MarkerCenter) >= 24.0f);
    TestTrue(TEXT("Reverse markers are on a separate lane"), Reverse.MarkerCenter.Y < Left.GetCenter().Y);
    TestTrue(TEXT("Self-transition clears the card"), Loop.Path.Num() == 4 && Loop.MarkerCenter.Y < Left.Min.Y);

    FGAEGraphNodeFactory Factory(nullptr);
    const TSharedPtr<SGraphNode> StateCard = Factory.CreateNodeWidget(First);
    const TSharedPtr<SGraphNode> Marker = Factory.CreateNodeWidget(Edges[0]);
    TestTrue(TEXT("Transition marker follows its endpoints"), Marker && Marker->RequiresSecondPassLayout());
    if (StateCard && Marker)
    {
        TSet<TSharedRef<SWidget>> Pins;
        StateCard->GetPins(Pins);
        TestEqual(TEXT("State card preserves graphical connection ports"), Pins.Num(), 2);
        Pins.Reset();
        Marker->GetPins(Pins);
        TestEqual(TEXT("Transition marker uses a single directed wire without intermediate ports"), Pins.Num(), 0);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEGraphDiagnosticsTest, "GameplayAbilityExtension.Editor.StateMachineDiagnostics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEGraphDiagnosticsTest::RunTest(const FString& Parameters)
{
    const TStrongObjectPtr<UGAEAbilityBlueprintFactory> Factory(NewObject<UGAEAbilityBlueprintFactory>());
    UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/GAE_Diagnostics_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    UGAEAbilityBlueprint* Blueprint = CastChecked<UGAEAbilityBlueprint>(Factory->FactoryCreateNew(
        UGAEAbilityBlueprint::StaticClass(), Package, TEXT("GAEDiagnosticsTest"), RF_Transient, nullptr, GWarn));
    UEdGraph& Graph = *Blueprint->StateMachineGraph;
    UGAEGraphNode_Entry* Entry = CastChecked<UGAEGraphNode_Entry>(Graph.Nodes[0]);
    UGAEGraphNode_State* State = AddGraphNode<UGAEGraphNode_State>(Graph);
    State->State.Name = TEXT("Prepare");
    State->State.Id = State->NodeGuid;
    UGAEGraphNode_Exit* Exit = AddGraphNode<UGAEGraphNode_Exit>(Graph);
    Graph.GetSchema()->TryCreateConnection(Entry->Output(), State->Input());
    Graph.GetSchema()->TryCreateConnection(State->Output(), Exit->Input());
    UGAEGraphNode_Transition* Transition = CastChecked<UGAEGraphNode_Transition>(Graph.Nodes.Last());

    const TSharedRef<FGAEAbilityBlueprintEditor> Toolkit = MakeShared<FGAEAbilityBlueprintEditor>();
    Toolkit->InitBlueprintEditor(EToolkitMode::Standalone, nullptr, {Blueprint}, false);
    if (const TSharedPtr<SDockTab> Results = Toolkit->GetTabManager()->FindExistingLiveTab(FBlueprintEditorTabs::CompilerResultsID))
    {
        Results->RequestCloseTab();
    }
    AddExpectedError(TEXT("needs a Trigger or Tick"), EAutomationExpectedErrorFlags::Contains, 0);
    {
        TGuardValue<bool> JumpToErrors(GetMutableDefault<UBlueprintEditorSettings>()->bJumpToNodeErrors, true);
        Toolkit->Compile();
    }
    TestTrue(TEXT("Compiling a state machine error opens Compiler Results"), Toolkit->GetTabManager()->FindExistingLiveTab(FBlueprintEditorTabs::CompilerResultsID).IsValid());
    TestEqual(TEXT("Compiling a state machine error retains its editor mode"), Toolkit->GetCurrentMode(), FGAEAbilityBlueprintEditor::StateMachineMode);
    TestTrue(TEXT("Transition tooltip has the diagnostic reason"), Transition->GetCompilerDiagnostic().ToString().Contains(TEXT("needs a Trigger or Tick")));
    TestTrue(TEXT("Transition diagnostics identify both endpoints"), Transition->GetCompilerDiagnostic().ToString().Contains(TEXT("Prepare → Exit")));

    Toolkit->SetCurrentMode(FBlueprintEditorApplicationModes::StandardBlueprintEditorMode);
    Toolkit->JumpToHyperlink(Transition, false);
    TestEqual(TEXT("A transition diagnostic navigates to the state machine mode"), Toolkit->GetCurrentMode(), FGAEAbilityBlueprintEditor::StateMachineMode);

    Transition->Transition.bTick = true;
    Transition->UpdateBlueprint();
    Toolkit->Compile();
    TestFalse(TEXT("Fixing and recompiling clears the old node error"), Transition->bHasCompilerMessage);
    TestEqual(TEXT("The fixed state machine compiles successfully"), Blueprint->Status.GetValue(), BS_UpToDate);

    if (const TSharedPtr<SDockTab> Results = Toolkit->GetTabManager()->FindExistingLiveTab(FBlueprintEditorTabs::CompilerResultsID))
    {
        Results->RequestCloseTab();
    }
    Transition->DestroyNode();
    Toolkit->Compile();
    TestEqual(TEXT("A state without an outgoing link produces a warning"), Blueprint->Status.GetValue(), BS_UpToDateWithWarnings);
    TestTrue(TEXT("A warning alone also opens Compiler Results"), Toolkit->GetTabManager()->FindExistingLiveTab(FBlueprintEditorTabs::CompilerResultsID).IsValid());
    TestTrue(TEXT("State diagnostic identifies the missing outgoing transition"), State->GetCompilerDiagnostic().ToString().Contains(TEXT("no outgoing transition")));

    Toolkit->CloseWindow(EAssetEditorCloseReason::AssetEditorHostClosed);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEGraphCopyTest, "GameplayAbilityExtension.Editor.StateMachineCopyPaste",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEGraphCopyTest::RunTest(const FString& Parameters)
{
    UGAEAbilityBlueprint* Asset = NewObject<UGAEAbilityBlueprint>();
    UGAEStateMachineGraph& Graph = *UGAEStateMachineGraph::Create(*Asset);
    UGAEGraphNode_State* From = AddGraphNode<UGAEGraphNode_State>(Graph);
    UGAEGraphNode_State* To = AddGraphNode<UGAEGraphNode_State>(Graph);
    From->State.Name = TEXT("Prepare");
    To->State.Name = TEXT("Finish");
    UGAEAction_AddLooseTags* Action = NewObject<UGAEAction_AddLooseTags>(From, NAME_None, RF_Transactional);
    Action->Id = FGuid::NewGuid();
    From->State.Actions.Add(Action);
    Graph.GetSchema()->TryCreateConnection(From->Output(), To->Input());
    UGAEGraphNode_Transition* Edge = CastChecked<UGAEGraphNode_Transition>(Graph.Nodes.Last());
    Edge->TransitionName = TEXT("When Ready");
    Edge->Transition.Priority = 5;
    UGAETrigger_ActionFinished* Trigger = NewObject<UGAETrigger_ActionFinished>(Edge);
    Trigger->ActionId = Action->Id;
    Edge->Transition.Triggers.Add(Trigger);

    const FString GroupText = GAEGraphClipboard::Export(Graph, {From, To});
    const FString TransitionText = GAEGraphClipboard::Export(Graph, {Edge});
    for (UGAEStateMachineGraph* Destination : {&Graph, UGAEStateMachineGraph::Create(*NewObject<UGAEAbilityBlueprint>())})
    {
        const TSet<UEdGraphNode*> Group = GAEGraphClipboard::Import(*Destination, GroupText, FVector2f(480, 280));
        TestEqual(TEXT("Copying both states includes their connecting transition"), Group.Num(), 3);
        UGAEGraphNode_Transition* PastedEdge = nullptr;
        for (UEdGraphNode* Node : Group)
        {
            if (UGAEGraphNode_Transition* Candidate = Cast<UGAEGraphNode_Transition>(Node))
            {
                PastedEdge = Candidate;
                break;
            }
        }
        if (!TestNotNull(TEXT("Transition was pasted"), PastedEdge))
        {
            return false;
        }
        TestTrue(TEXT("Pasted transition links the two copied states"), Group.Contains(PastedEdge->Source()) && Group.Contains(PastedEdge->Target()));
        TestNotEqual(TEXT("Pasting creates a new transition ID"), PastedEdge->Transition.Id, Edge->Transition.Id);
        TestEqual(TEXT("Transition priority is preserved"), PastedEdge->Transition.Priority, 5);
        TestEqual(TEXT("Transition name is preserved"), PastedEdge->TransitionName, FName(TEXT("When Ready")));
        const UGAEGraphNode_State* PastedFrom = Cast<UGAEGraphNode_State>(PastedEdge->Source());
        const UGAEAction* PastedAction = PastedFrom && PastedFrom->State.Actions.Num() == 1 ? PastedFrom->State.Actions[0].Get() : nullptr;
        const UGAETrigger_ActionFinished* PastedTrigger = PastedEdge->Transition.Triggers.Num() == 1
            ? Cast<UGAETrigger_ActionFinished>(PastedEdge->Transition.Triggers[0]) : nullptr;
        if (!TestNotNull(TEXT("State action was deep copied"), PastedAction) || !TestNotNull(TEXT("Transition trigger was deep copied"), PastedTrigger))
        {
            return false;
        }
        TestTrue(TEXT("The copied action belongs to the copied state"), PastedAction->GetOuter() == PastedFrom);
        TestNotEqual(TEXT("The copied action gets a fresh ID"), PastedAction->Id, Action->Id);
        TestEqual(TEXT("Action Finished is remapped to the copied action"), PastedTrigger->ActionId, PastedAction->Id);
    }

    const TSet<UEdGraphNode*> SingleEdge = GAEGraphClipboard::Import(Graph, TransitionText, FVector2f(400, 220));
    if (TestEqual(TEXT("A standalone transition can be pasted in its source graph"), SingleEdge.Num(), 1))
    {
        const UGAEGraphNode_Transition* Duplicate = CastChecked<UGAEGraphNode_Transition>(*SingleEdge.CreateConstIterator());
        TestTrue(TEXT("A standalone transition keeps both original endpoints"), Duplicate->Source() == From && Duplicate->Target() == To);
    }
    TestTrue(TEXT("An entry node is not eligible for copy"), GAEGraphClipboard::Export(Graph, {Graph.Nodes[0]}).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAEGraphShortcutsTest, "GameplayAbilityExtension.Editor.StateMachineShortcuts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAEGraphShortcutsTest::RunTest(const FString& Parameters)
{
    const auto Factory = TStrongObjectPtr<UGAEAbilityBlueprintFactory>(NewObject<UGAEAbilityBlueprintFactory>());
    UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/GAE_Shortcuts_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    UGAEAbilityBlueprint* Blueprint = CastChecked<UGAEAbilityBlueprint>(Factory->FactoryCreateNew(
        UGAEAbilityBlueprint::StaticClass(), Package, TEXT("GAEShortcutsTest"), RF_Transient, nullptr, GWarn));
    UEdGraph& Graph = *Blueprint->StateMachineGraph;
    UEdGraphNode* Entry = Graph.Nodes[0];
    UGAEGraphNode_State* First = AddGraphNode<UGAEGraphNode_State>(Graph);
    UGAEGraphNode_State* Second = AddGraphNode<UGAEGraphNode_State>(Graph);
    UGAEGraphNode_Exit* Exit = AddGraphNode<UGAEGraphNode_Exit>(Graph);
    First->State.Name = TEXT("Ready");
    Second->State.Name = TEXT("Finish");
    First->NodePosY = 80;
    Second->NodePosY = 210;
    Exit->NodePosX = 600;
    Exit->NodePosY = 260;
    Graph.GetSchema()->TryCreateConnection(First->Output(), Second->Input());
    UGAEGraphNode_Transition* Edge = CastChecked<UGAEGraphNode_Transition>(Graph.Nodes.Last());

    const TSharedRef<FGAEAbilityBlueprintEditor> Toolkit = MakeShared<FGAEAbilityBlueprintEditor>();
    Toolkit->InitBlueprintEditor(EToolkitMode::Standalone, nullptr, {Blueprint}, false);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Toolkit, Entry, First, Second, Exit, Edge]()
    {
        const TSharedPtr<SGraphEditor> Widget = Toolkit->MachineGraph.Pin();
        if (!TestTrue(TEXT("State machine graph editor is open"), Widget.IsValid()))
        {
            Toolkit->CloseWindow(EAssetEditorCloseReason::AssetEditorHostClosed);
            return true;
        }
        SGraphPanel* Panel = Widget->GetGraphPanel();
        Panel->Update();
        FSlateApplication& Slate = FSlateApplication::Get();
        Panel->SlatePrepass(1.0f);
        Panel->Tick(FGeometry::MakeRoot(FVector2f(1000.0f, 700.0f), FSlateLayoutTransform()), Slate.GetCurrentTime(), 0.0f);
        Toolkit->FocusMachineGraph(FGeometry(), FPointerEvent(0, FVector2D::ZeroVector, FVector2D::ZeroVector,
            TSet<FKey>(), EKeys::LeftMouseButton, 0, FModifierKeysState()));
        TestTrue(TEXT("Clicking the state machine gives the canvas keyboard focus"), Slate.GetKeyboardFocusedWidget().Get() == Panel);
        const auto Press = [&Slate](FKey Key)
        {
            return Slate.ProcessKeyDownEvent(FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0));
        };

        const auto NodeSize = [Panel](const UEdGraphNode* Node)
        {
            return FVector2f(Panel->GetNodeWidgetFromGuid(Node->NodeGuid)->GetDesiredSize());
        };
        const FVector2f FirstSize = NodeSize(First);
        const FVector2f ExitSize = NodeSize(Exit);
        const int32 OriginalMarkerY = Edge->NodePosY;
        Widget->SetNodeSelection(First, true);
        Widget->SetNodeSelection(Second, true);
        Widget->SetNodeSelection(Exit, true);
        Widget->SetNodeSelection(Edge, true);
        TestTrue(TEXT("Q is routed to horizontal alignment"), Press(EKeys::Q));
        TestEqual(TEXT("Leftmost card anchors the row"), First->NodePosY, 80);
        TestEqual(TEXT("The stacked state is aligned to the same row"), Second->NodePosY, First->NodePosY);
        TestTrue(TEXT("Stacked nodes get enough horizontal space"), Second->NodePosX > First->NodePosX + FirstSize.X);
        TestEqual(TEXT("The remote card keeps its X position"), Exit->NodePosX, 600);
        TestTrue(TEXT("Cards of different heights are aligned by their centers"),
            FMath::IsNearlyEqual(First->NodePosY + FirstSize.Y * 0.5f, Exit->NodePosY + ExitSize.Y * 0.5f, 0.5f));
        TestEqual(TEXT("Unselected Entry keeps its position"), Entry->NodePosY, 0);
        TestEqual(TEXT("Transition uses automatic layout and keeps stored position"), Edge->NodePosY, OriginalMarkerY);
        TestEqual(TEXT("Alignment preserves the selection"), Widget->GetSelectedNodes().Num(), 4);
        TestTrue(TEXT("Alignment is undoable as a single operation"), GEditor->UndoTransaction());
        TestEqual(TEXT("Undo restores the second state's X"), Second->NodePosX, 0);
        TestEqual(TEXT("Undo restores the second state's Y"), Second->NodePosY, 210);
        TestEqual(TEXT("Undo restores the exit's Y"), Exit->NodePosY, 260);
        Panel->Update();
        Panel->SlatePrepass(1.0f);
        Panel->Tick(FGeometry::MakeRoot(FVector2f(1000.0f, 700.0f), FSlateLayoutTransform()), Slate.GetCurrentTime(), 0.0f);
        Widget->ClearSelectionSet();
        Widget->SetNodeSelection(Edge, true);
        const TSharedPtr<SGraphNode> Marker = Panel->GetNodeWidgetFromGuid(Edge->NodeGuid);
        TestTrue(TEXT("F2 is routed to the graphical transition"), Press(EKeys::F2));
        if (TestNotNull(TEXT("The transition marker exists"), Marker.Get()))
        {
            TestTrue(TEXT("F2 requests the transition inline rename"), Marker->IsRenamePending());
            Marker->ApplyRename();
            TestTrue(TEXT("The transition rename field takes keyboard focus"), Slate.GetKeyboardFocusedWidget().Get() != Panel);
            Slate.ProcessKeyCharEvent(FCharacterEvent(TEXT('N'), FModifierKeysState(), 0, false));
            Press(EKeys::Enter);
            TestEqual(TEXT("The inline transition edit commits its name"), Edge->TransitionName, FName(TEXT("N")));
        }

        Slate.SetKeyboardFocus(Panel->AsShared(), EFocusCause::SetDirectly);
        TestTrue(TEXT("Delete is routed to the selected transition"), Press(EKeys::Delete));
        TestFalse(TEXT("Deleting the marker removes the transition and its wire"), Widget->GetCurrentGraph()->Nodes.Contains(Edge));
        TestTrue(TEXT("Both endpoint pins are disconnected"), First->Output()->LinkedTo.IsEmpty() && Second->Input()->LinkedTo.IsEmpty());

        Widget->GetCurrentGraph()->GetSchema()->TryCreateConnection(First->Output(), Second->Input());
        UEdGraphNode* RestoredEdge = Widget->GetCurrentGraph()->Nodes.Last();
        Panel->Update();
        Panel->SlatePrepass(1.0f);
        Panel->Tick(FGeometry::MakeRoot(FVector2f(1000.0f, 700.0f), FSlateLayoutTransform()), Slate.GetCurrentTime(), 0.0f);
        Widget->ClearSelectionSet();
        Widget->SetNodeSelection(First, true);
        const TSharedPtr<SGraphNode> Card = Panel->GetNodeWidgetFromGuid(First->NodeGuid);
        TestTrue(TEXT("F2 is routed to the selected state"), Press(EKeys::F2));
        if (TestNotNull(TEXT("The state card exists"), Card.Get()))
        {
            TestTrue(TEXT("F2 requests the state inline rename"), Card->IsRenamePending());
            Card->ApplyRename();
            Slate.ProcessKeyCharEvent(FCharacterEvent(TEXT('R'), FModifierKeysState(), 0, false));
            Press(EKeys::Enter);
            TestEqual(TEXT("The inline state edit commits its name"), First->State.Name, FName(TEXT("R")));
        }
        Slate.SetKeyboardFocus(Panel->AsShared(), EFocusCause::SetDirectly);
        TestTrue(TEXT("Delete is routed to the selected state"), Press(EKeys::Delete));
        TestFalse(TEXT("The state is removed"), Widget->GetCurrentGraph()->Nodes.Contains(First));
        TestFalse(TEXT("Deleting a state also removes the attached transition"), Widget->GetCurrentGraph()->Nodes.Contains(RestoredEdge));
        Toolkit->CloseWindow(EAssetEditorCloseReason::AssetEditorHostClosed);
        return true;
    }));
    return true;
}
#endif
