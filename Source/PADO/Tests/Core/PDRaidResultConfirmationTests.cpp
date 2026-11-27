#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDTestWorldUtils.h"
#include "Character/PDPlayerController.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/PlayerState.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidResultConfirmationTest, "PADO.Core.Raid.ResultConfirmation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidResultConfirmationTest::RunTest(const FString&)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("Confirmation world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Mode = World->SpawnActor<APDRaidGameMode>();
	auto* State = World->SpawnActor<APDRaidGameState>();
	Mode->GameState = State;
	World->SetGameState(State);
	Mode->RaidId = FGuid::NewGuid();
	FindFProperty<FNameProperty>(AGameMode::StaticClass(), TEXT("MatchState"))->SetPropertyValue_InContainer(Mode, MatchState::InProgress);
	TArray<APDPlayerController*> Controllers;
	TArray<APlayerState*> Players;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		auto* Controller = World->SpawnActor<APDPlayerController>();
		auto* Player = World->SpawnActor<APlayerState>();
		Controller->PlayerState = Player;
		Player->SetOwner(Controller);
		Controllers.Add(Controller);
		Players.Add(Player);
	}
	State->InitializeRaidParticipants(Players);
	Mode->AcknowledgeRaidResult(Controllers[0], Mode->RaidId);
	TestTrue(TEXT("Active player cannot confirm a future result"), Mode->AcknowledgedRaidResults.IsEmpty());
	State->BeginExtraction(Players[0], TEXT("Exit"), 5.f, 5.);
	State->CompleteExtraction(Players[0]);
	Mode->AcknowledgeRaidResult(Controllers[0], FGuid::NewGuid());
	TestTrue(TEXT("Previous raid confirmation is rejected"), Mode->AcknowledgedRaidResults.IsEmpty());
	Mode->AcknowledgeRaidResult(Controllers[0], Mode->RaidId);
	TestTrue(TEXT("Entering spectate cannot acknowledge the final report"), Mode->AcknowledgedRaidResults.IsEmpty());
	for (int32 Index = 1; Index < 4; ++Index) State->FailParticipant(Players[Index]);
	Mode->EnterSpectating(Players[3], false);
	TestEqual(TEXT("The last resolved player opens their report first"), State->GetRaidDebriefGate().Finisher.Get(), Players[3]);
	TestFalse(TEXT("Spectators still wait after the party has resolved"), State->GetRaidDebriefGate().bReleased);
	TestFalse(TEXT("Resolved party does not return before confirmations"), Mode->AreRaidResultsAcknowledged());
	Mode->AcknowledgeRaidResult(Controllers[0], Mode->RaidId);
	TestTrue(TEXT("An observer cannot complete before the finisher"), Mode->AcknowledgedRaidResults.IsEmpty());
	Mode->AcknowledgeRaidResult(Controllers[3], Mode->RaidId);
	Mode->AcknowledgeRaidResult(Controllers[3], Mode->RaidId);
	TestEqual(TEXT("Repeated confirmation counts once"), Mode->AcknowledgedRaidResults.Num(), 1);
	TestTrue(TEXT("The finisher's acknowledgment releases the report for observers"), State->GetRaidDebriefGate().bReleased);
	Mode->AcknowledgeRaidResult(Controllers[0], Mode->RaidId);
	Mode->AcknowledgeRaidResult(Controllers[1], Mode->RaidId);
	TestFalse(TEXT("Three confirmations cannot skip the fourth player"), Mode->AreRaidResultsAcknowledged());
	Mode->AcknowledgeRaidResult(Controllers[2], Mode->RaidId);
	TestTrue(TEXT("Mixed success/failure party is ready after all four confirm"), Mode->AreRaidResultsAcknowledged());
	Mode->AcknowledgedRaidResults.Remove(Players[3]);
	State->MarkParticipantLeaving(Players[3]);
	TestTrue(TEXT("Explicit leaver does not hold the party"), Mode->AreRaidResultsAcknowledged());
	Mode->AcknowledgedRaidResults.Remove(Players[2]);
	Players[2]->SetOwner(nullptr);
	TestTrue(TEXT("Disconnected owner does not hold the party"), Mode->AreRaidResultsAcknowledged());
	Mode->AcknowledgedRaidResults.Reset();
	State->RaidDebriefGate.bReleased = false;
	Mode->bRaidResultFinalized = true;
	Mode->FinalizeRaidIfResolved();
	TestTrue(TEXT("A departing finisher releases the report without confirmation"), State->GetRaidDebriefGate().bReleased);
	TestFalse(TEXT("Connected observers still need to complete"), Mode->AreRaidResultsAcknowledged());
	Mode->RaidId = FGuid::NewGuid();
	Mode->AcknowledgedRaidResults.Reset();
	TestFalse(TEXT("New raid has no inherited confirmation"), Mode->AreRaidResultsAcknowledged());
	const UFunction* Rpc = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ServerAcknowledgeRaidResult"));
	TestTrue(TEXT("Confirmation uses owning reliable server RPC"), Rpc && Rpc->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetServer | FUNC_NetReliable)));
	return true;
}
#endif
