#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Map/PDMapData.h"
#include "Map/PDMapPingComponent.h"
#include "Map/PDMapPingState.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"
#include "UObject/UnrealType.h"

namespace PDMapNetwork
{
    UWorld* World(ENetMode Mode)
    {
        for (const FWorldContext& Context : GEngine->GetWorldContexts())
            if (Context.World() && Context.World()->GetNetMode() == Mode) return Context.World();
        return nullptr;
    }
    // Test-only calibration for the station fixture. No level/config asset changes.
    void Calibrate(UWorld* InWorld)
    {
        if (UPDMapData::FindForWorld(InWorld)) return;
        UPDMapData* Map = NewObject<UPDMapData>(InWorld);
        Map->Level = InWorld;
        Map->ImageSize = FIntPoint(1000, 1000);
        for (const FVector4& P : {FVector4(5000,-5000,0,0), FVector4(5000,5000,1000,0), FVector4(-5000,-5000,0,1000)})
        {
            FPDMapReferencePoint& Point = Map->ReferencePoints.AddDefaulted_GetRef();
            Point.World = FVector2D(P.X, P.Y);
            Point.Pixel = FVector2D(P.Z, P.W);
        }
        GetMutableDefault<UPDUISettings>()->Maps.Add(Map);
    }
    TArray<FPDRaidParticipant>& Participants(APDRaidGameState* Raid)
    {
        return *FindFProperty<FArrayProperty>(APDRaidGameState::StaticClass(), TEXT("RaidParticipants"))->ContainerPtrToValuePtr<TArray<FPDRaidParticipant>>(Raid);
    }
    struct FRun
    {
        FAutomationTestBase* Test = nullptr;
        double Start = FPlatformTime::Seconds();
        TWeakObjectPtr<APDRaidGameState> Raid;
        TWeakObjectPtr<UPDMapScreenWidget> Screen;
        int32 Step = 0;
    };
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FPDMapHostFlow, TSharedPtr<PDMapNetwork::FRun>, Run);
bool FPDMapHostFlow::Update()
{
    using namespace PDMapNetwork;
    if (FPlatformTime::Seconds() - Run->Start > 100) return true;
    UWorld* W = World(NM_ListenServer);
    if (!W) return false;
    Calibrate(W);
    if (!Run->Raid.IsValid())
    {
        AGameStateBase* Old = W->GetGameState();
        APDRaidGameState* Raid = W->SpawnActor<APDRaidGameState>();
        W->SetGameState(Raid);
        if (Old) Old->Destroy();
        FindFProperty<FNameProperty>(AGameState::StaticClass(), TEXT("MatchState"))->SetPropertyValue_InContainer(Raid, MatchState::InProgress);
        *FindFProperty<FStructProperty>(APDRaidGameState::StaticClass(), TEXT("RaidId"))->ContainerPtrToValuePtr<FGuid>(Raid) = FGuid::NewGuid();
        Run->Raid = Raid;
    }
    APDRaidGameState* Raid = Run->Raid.Get();
    for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It)
    {
        APlayerController* PC = It->Get();
        if (!PC || !PC->PlayerState) continue;
        auto& List = Participants(Raid);
        int32 Index = List.IndexOfByPredicate([PC](const FPDRaidParticipant& P) { return P.PlayerState == PC->PlayerState; });
        if (Index == INDEX_NONE)
        {
            Index = List.AddDefaulted();
            List[Index].PlayerState = PC->PlayerState;
            if (PC->IsLocalController()) UPDMapPingComponent::Find(PC)->RequestPing(FVector(-1000, 0, 0));
        }
        APDMapPingState* State = APDMapPingState::Find(W);
        const FPDMapPing* Ping = State ? State->FindPing(PC->PlayerState) : nullptr;
        if (!PC->IsLocalController() && Ping)
        {
            if (FMath::IsNearlyEqual(Ping->Location.X, 200.0)) List[Index].State = EPDRaidParticipantState::Failed;
            if (FMath::IsNearlyEqual(Ping->Location.X, 300.0)) List[Index].bLeaving = true;
        }
    }
    Raid->ForceNetUpdate();
    return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapHostTest, "PADO.MapNetwork.Host", EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDMapHostTest::RunTest(const FString&)
{
    auto Run = MakeShared<PDMapNetwork::FRun>(); Run->Test = this;
    ADD_LATENT_AUTOMATION_COMMAND(FPDMapHostFlow(Run));
    return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FPDMapClientFlow, TSharedPtr<PDMapNetwork::FRun>, Run);
bool FPDMapClientFlow::Update()
{
    using namespace PDMapNetwork;
    if (FPlatformTime::Seconds() - Run->Start > 50)
    {
        Run->Test->AddError(FString::Printf(TEXT("Map network timed out at step %d"), Run->Step)); return true;
    }
    UWorld* W = World(NM_Client);
    APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
    APDRaidGameState* Raid = W ? W->GetGameState<APDRaidGameState>() : nullptr;
    UPDMapPingComponent* Commands = UPDMapPingComponent::Find(PC);
    APDMapPingState* State = APDMapPingState::Find(W);
    if (!PC || !PC->PlayerState || !Raid || !Raid->HasMatchStarted() || !Commands || !State) return false;
    const FPDRaidParticipant* Self = Raid->GetRaidParticipants().FindByPredicate([PC](const FPDRaidParticipant& P) { return P.PlayerState == PC->PlayerState; });
    if (!Self) return false;
    Calibrate(W);
    const FPDMapPing* Own = State->FindPing(PC->PlayerState);
    TArray<FPDMapPing> Current; State->GetCurrentPings(Current);
    if (Run->Step == 0)
    {
        // Real screen right-click -> owning component RPC -> shared replicated actor.
        UPDUISubsystem* UI = PC->GetLocalPlayer()->GetSubsystem<UPDUISubsystem>();
        Run->Screen = Cast<UPDMapScreenWidget>(UI->PushWidgetToLayer(EPDUILayer::Menu, UPDMapScreenWidget::StaticClass()));
        if (!Run->Screen.IsValid()) return false;
        FVector2D Pixel; Run->Screen->GetMap()->WorldToImage({100,0}, Pixel);
        Run->Screen->HandleRightClick(Run->Screen->ImageToLocal(Pixel));
        Run->Step = 1;
    }
    else if (Run->Step == 1 && Own && FMath::IsNearlyEqual(Own->Location.X, 100.0))
    {
        Run->Test->TestEqual(TEXT("Both host and client pings replicate"), Current.Num(), 2);
        Commands->RequestPing(FVector(200,0,0)); Run->Step = 2;
    }
    else if (Run->Step == 2 && Own && FMath::IsNearlyEqual(Own->Location.X, 200.0) && Self->State == EPDRaidParticipantState::Failed)
    {
        Run->Test->TestEqual(TEXT("Replacement leaves exactly two pings"), Current.Num(), 2);
        Run->Test->TestTrue(TEXT("Spectator retains their ping"), Own != nullptr);
        FVector2D Pixel; Run->Screen->GetMap()->WorldToImage({200,0}, Pixel);
        Run->Screen->HandleRightClick(Run->Screen->ImageToLocal(Pixel)); Run->Step = 3;
    }
    else if (Run->Step == 3 && !Own)
    {
        Run->Test->TestEqual(TEXT("Right-click cancellation preserves the host ping"), Current.Num(), 1);
        Commands->RequestPing(FVector(300,0,0)); Run->Step = 4;
    }
    else if (Run->Step == 4 && Self->bLeaving && !Own)
    {
        Run->Test->TestEqual(TEXT("Spectator ping accepted then leaving hides it; host ping survives"), Current.Num(), 1);
        Run->Screen->DeactivateWidget(); return true;
    }
    return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapClientTest, "PADO.MapNetwork.Client", EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDMapClientTest::RunTest(const FString&)
{
    auto Run = MakeShared<PDMapNetwork::FRun>(); Run->Test = this;
    ADD_LATENT_AUTOMATION_COMMAND(FPDMapClientFlow(Run));
    return true;
}
#endif
