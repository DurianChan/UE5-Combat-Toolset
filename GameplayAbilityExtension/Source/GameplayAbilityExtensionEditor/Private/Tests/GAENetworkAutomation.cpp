#include "Tests/GAENetworkAutomationTypes.h"

#include "AbilitySystemComponent.h"
#include "Actions/GAEBuiltinActions.h"
#include "Editor.h"
#include "Engine/NetDriver.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerState.h"
#include "Misc/AutomationTest.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tests/AutomationEditorCommon.h"
#include "Transitions/GAEBuiltinTriggers.h"

namespace
{
FGameplayTag NetworkTestTag()
{
    return FGameplayTag::RequestGameplayTag(TEXT("GAE.StateMachine.StateEntered"));
}
}

void UGAENetworkAutomationAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerData)
{
    if (!CompiledStateMachine)
    {
        FGAEStateMachineBuilder Builder(this);
        const int32 Ready = Builder.AddState(TEXT("Ready"));
        const int32 First = Builder.AddState(TEXT("ComboOne"));
        const int32 Second = Builder.AddState(TEXT("ComboTwo"));
        const int32 Reject = Builder.AddState(TEXT("Rejected"));
        const int32 Authority = Builder.AddState(TEXT("Authority"));
        const int32 Exit = Builder.AddExit(TEXT("Exit"));
        Builder.SetEntry(Ready);

        const auto AddPrediction = [&Builder](int32 From, int32 To, bool bPressed)
        {
            const int32 Index = Builder.AddTransition(From, To);
            Builder.Transition(Index).NetMode = EGAETransitionNetMode::ClientPredicted;
            Builder.AddTrigger<UGAETrigger_Input>(Index)->bPressed = bPressed;
            return Index;
        };
        AddPrediction(Ready, First, true);
        AddPrediction(First, Second, false);
        const int32 Rejected = AddPrediction(Second, Reject, true);
        Builder.Transition(Rejected).Conditions.Rows.Add({NewObject<UGAENetworkRejectCondition>(this)});
        Builder.AddAction<UGAEAction_AddLooseTags>(Reject)->Tags.AddTag(NetworkTestTag());
        AddPrediction(Authority, Exit, false);

        const int32 Sync = Builder.AddTransition(Second, Authority);
        Builder.Transition(Sync).NetMode = EGAETransitionNetMode::ServerAuthority;
        Builder.AddTrigger<UGAETrigger_GameplayEvent>(Sync)->Tag = NetworkTestTag();
        UGAEAction_AddLooseTags* ServerAction = Builder.AddAction<UGAEAction_AddLooseTags>(Authority);
        ServerAction->Tags.AddTag(NetworkTestTag());
        ServerAction->bRunOnClient = false;
        CompiledStateMachine = Builder.Build();
    }
    Super::ActivateAbility(Handle, Info, ActivationInfo, TriggerData);
}

AGAENetworkAutomationPawn::AGAENetworkAutomationPawn()
{
    bReplicates = true;
    ASC = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
    ASC->SetIsReplicated(true);
}

UAbilitySystemComponent* AGAENetworkAutomationPawn::GetAbilitySystemComponent() const
{
    return ASC;
}

void AGAENetworkAutomationPawn::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);
    ASC->InitAbilityActorInfo(this, this);
    if (HasAuthority() && !ASC->FindAbilitySpecFromClass(UGAENetworkAutomationAbility::StaticClass()))
    {
        ASC->GiveAbility(FGameplayAbilitySpec(UGAENetworkAutomationAbility::StaticClass(), 1));
    }
}

void AGAENetworkAutomationPawn::OnRep_Controller()
{
    Super::OnRep_Controller();
    ASC->InitAbilityActorInfo(this, this);
}

AGAENetworkAutomationMode::AGAENetworkAutomationMode()
{
    DefaultPawnClass = AGAENetworkAutomationPawn::StaticClass();
}

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
class FGAENetworkScenario
{
public:
    explicit FGAENetworkScenario(FAutomationTestBase& InTest) : Test(InTest), Started(FPlatformTime::Seconds()) {}

    bool Update()
    {
        if (FPlatformTime::Seconds() - Started > 50)
        {
            Test.AddError(FString::Printf(TEXT("Timed out in multiplayer stage %d. Server=%s Client=%s."),
                Stage, *GetNameSafe(Server.Get()), *GetNameSafe(Client.Get())));
            return true;
        }

        if (Stage == 0)
        {
            return LocatePlayers();
        }
        UAbilitySystemComponent* ClientASC = Client->GetAbilitySystemComponentFromActorInfo();
        UAbilitySystemComponent* ServerASC = Server->GetAbilitySystemComponentFromActorInfo();
        switch (Stage)
        {
        case 1:
            if (AtBoth(TEXT("Ready")))
            {
                Press(true);
                Test.TestEqual(TEXT("First combo step predicted immediately"), Client->GetCurrentStateName(), FName(TEXT("ComboOne")));
                Press(false);
                Test.TestEqual(TEXT("Second combo step predicted before first acknowledgment"), Client->GetCurrentStateName(), FName(TEXT("ComboTwo")));
                ++Stage;
            }
            break;
        case 2:
            if (AtBoth(TEXT("ComboTwo")))
            {
                Press(true);
                Test.TestEqual(TEXT("Client speculates the transition that will be rejected"), Client->GetCurrentStateName(), FName(TEXT("Rejected")));
                Test.TestTrue(TEXT("Predicted state's scoped tag applied"), ClientASC->HasMatchingGameplayTag(NetworkTestTag()));
                ++Stage;
            }
            break;
        case 3:
            if (AtBoth(TEXT("ComboTwo")))
            {
                Test.TestFalse(TEXT("Correction cleans predicted state's scoped tag"), ClientASC->HasMatchingGameplayTag(NetworkTestTag()));
                Test.TestTrue(TEXT("Prediction hook sees the three transmitted sequences"),
                    Client->SentPredictions == TArray<int32>{1, 2, 3});
                Test.TestTrue(TEXT("Correction hook acknowledges the rejected prediction sequence"),
                    Client->Corrections == TArray<int32>{3});
                FGameplayEventData Payload;
                Payload.EventTag = NetworkTestTag();
                ServerASC->HandleGameplayEvent(NetworkTestTag(), &Payload);
                ++Stage;
            }
            break;
        case 4:
            if (AtBoth(TEXT("Authority")))
            {
                Test.TestTrue(TEXT("Server-only Action ran on dedicated server"), ServerASC->HasMatchingGameplayTag(NetworkTestTag()));
                Test.TestFalse(TEXT("Server-only Action skipped on owner"), ClientASC->HasMatchingGameplayTag(NetworkTestTag()));
                Press(false);
                ++Stage;
            }
            break;
        case 5:
            if (!Client->IsActive() && !Server->IsActive())
            {
                Test.TestEqual(TEXT("Successful predicted Exit result on client"), Client->GetLastStateMachineResult(), EGAEResult::Succeeded);
                Test.TestEqual(TEXT("Successful predicted Exit result on server"), Server->GetLastStateMachineResult(), EGAEResult::Succeeded);
                ClientASC->TryActivateAbility(ClientHandle);
                ++Stage;
            }
            break;
        case 6:
            if (AtBoth(TEXT("Ready")))
            {
                ServerASC->CancelAbilityHandle(ServerHandle);
                ++Stage;
            }
            break;
        case 7:
            if (!Client->IsActive() && !Server->IsActive())
            {
                Test.TestEqual(TEXT("Cancellation client result"), Client->GetLastStateMachineResult(), EGAEResult::Failed);
                Test.TestEqual(TEXT("Cancellation server result"), Server->GetLastStateMachineResult(), EGAEResult::Failed);
                ClientASC->TryActivateAbility(ClientHandle);
                ++Stage;
            }
            break;
        case 8:
            if (AtBoth(TEXT("Ready")))
            {
                ClientASC->CancelAbilityHandle(ClientHandle);
                ++Stage;
            }
            break;
        case 9:
            if (!Client->IsActive() && !Server->IsActive())
            {
                Test.TestEqual(TEXT("Owner cancellation reaches server"), Server->GetLastStateMachineResult(), EGAEResult::Failed);
                return true;
            }
            break;
        }
        return false;
    }

private:
    bool LocatePlayers()
    {
        UWorld* ServerWorld = nullptr;
        TArray<AGAENetworkAutomationPawn*> Clients;
        for (const FWorldContext& Context : GEngine->GetWorldContexts())
        {
            UWorld* World = Context.World();
            if (!World || Context.WorldType != EWorldType::PIE)
            {
                continue;
            }
            if (World->GetNetMode() == NM_DedicatedServer)
            {
                ServerWorld = World;
            }
            else if (World->GetNetMode() == NM_Client)
            {
                const APlayerController* Controller = World->GetFirstPlayerController();
                AGAENetworkAutomationPawn* Pawn = Controller ? Cast<AGAENetworkAutomationPawn>(Controller->GetPawn()) : nullptr;
                if (Pawn && Pawn->GetPlayerState())
                {
                    Clients.Add(Pawn);
                }
            }
        }
        if (!ServerWorld || Clients.Num() != 2)
        {
            return false;
        }

        AGAENetworkAutomationPawn* Owner = Clients[0];
        const int32 PlayerId = Owner->GetPlayerState()->GetPlayerId();
        AGAENetworkAutomationPawn* ServerPawn = nullptr;
        for (TActorIterator<AGAENetworkAutomationPawn> It(ServerWorld); It; ++It)
        {
            if (It->GetPlayerState() && It->GetPlayerState()->GetPlayerId() == PlayerId)
            {
                ServerPawn = *It;
                break;
            }
        }
        if (!ServerPawn)
        {
            return false;
        }

        UClass* Class = UGAENetworkAutomationAbility::StaticClass();
        UAbilitySystemComponent* ClientASC = Owner->GetAbilitySystemComponent();
        UAbilitySystemComponent* ServerASC = ServerPawn->GetAbilitySystemComponent();
        const FGameplayAbilitySpec* ClientSpec = ClientASC->FindAbilitySpecFromClass(Class);
        const FGameplayAbilitySpec* ServerSpec = ServerASC->FindAbilitySpecFromClass(Class);
        Client = ClientSpec ? Cast<UGAENetworkAutomationAbility>(ClientSpec->GetPrimaryInstance()) : nullptr;
        Server = ServerSpec ? Cast<UGAENetworkAutomationAbility>(ServerSpec->GetPrimaryInstance()) : nullptr;
        if (!Client.IsValid() || !Server.IsValid())
        {
            return false;
        }

#if DO_ENABLE_NET_TEST
        const FPacketSimulationSettings& Settings = ServerWorld->GetNetDriver()->PacketSimulationSettings;
        Test.TestEqual(TEXT("Server outgoing packet latency"), Settings.PktLagMin, 200);
        Test.TestEqual(TEXT("Server outgoing packet loss"), Settings.PktLoss, 5);
#endif
        const FGameplayAbilitySpec* Observer = Clients[1]->GetAbilitySystemComponent()->FindAbilitySpecFromClass(Class);
        Test.TestTrue(TEXT("Other client's own ability is idle"), !Observer || !Observer->IsActive());
        ClientHandle = ClientSpec->Handle;
        ServerHandle = ServerSpec->Handle;
        Test.TestTrue(TEXT("Predictive ability activation starts"), ClientASC->TryActivateAbility(ClientHandle));
        ++Stage;
        return false;
    }

    bool AtBoth(FName Name) const
    {
        return Client->GetCurrentStateName() == Name && Server->GetCurrentStateName() == Name;
    }

    void Press(bool bPressed) const
    {
        if (bPressed)
        {
            Client->InputPressed(ClientHandle, Client->GetCurrentActorInfo(), Client->GetCurrentActivationInfo());
        }
        else
        {
            Client->InputReleased(ClientHandle, Client->GetCurrentActorInfo(), Client->GetCurrentActivationInfo());
        }
    }

    FAutomationTestBase& Test;
    const double Started;
    int32 Stage = 0;
    TWeakObjectPtr<UGAENetworkAutomationAbility> Server;
    TWeakObjectPtr<UGAENetworkAutomationAbility> Client;
    FGameplayAbilitySpecHandle ServerHandle;
    FGameplayAbilitySpecHandle ClientHandle;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGAENetworkTest, "GameplayAbilityExtension.Network.DedicatedServerPrediction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGAENetworkTest::RunTest(const FString& Parameters)
{
    UWorld* Level = FAutomationEditorCommonUtils::CreateNewMap();
    if (!TestNotNull(TEXT("Transient PIE test map"), Level))
    {
        return false;
    }
    Level->SpawnActor<APlayerStart>(FVector(0, 0, 180), FRotator::ZeroRotator);
    Level->SpawnActor<APlayerStart>(FVector(350, 0, 180), FRotator::ZeroRotator);
    Level->GetWorldSettings()->DefaultGameMode = AGAENetworkAutomationMode::StaticClass();

    FRequestPlaySessionParams Request;
    ULevelEditorPlaySettings* Settings = NewObject<ULevelEditorPlaySettings>();
    Settings->SetPlayNetMode(EPlayNetMode::PIE_Client);
    Settings->SetPlayNumberOfClients(2);
    Settings->SetRunUnderOneProcess(true);
    Settings->NetworkEmulationSettings.bIsNetworkEmulationEnabled = true;
    Settings->NetworkEmulationSettings.EmulationTarget = NetworkEmulationTarget::Server;
    Settings->NetworkEmulationSettings.OutPackets = {200, 200, 5};
    Settings->NetworkEmulationSettings.InPackets = {200, 200, 5};
    Request.EditorPlaySettings = Settings;
    Request.GameModeOverride = AGAENetworkAutomationMode::StaticClass();
    Request.bAllowOnlineSubsystem = false;
    GEditor->RequestPlaySession(Request);

    const TSharedRef<FGAENetworkScenario> Scenario = MakeShared<FGAENetworkScenario>(*this);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Scenario] { return Scenario->Update(); }));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
