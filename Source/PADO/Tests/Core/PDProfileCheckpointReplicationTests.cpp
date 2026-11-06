#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Slate/SceneViewport.h"
#include "Widgets/SViewport.h"

namespace PDProfileCheckpointReplicationTests
{
/** A delivered checkpoint waits for PlayerState, then uses the real profile file save. */
class FDelayedPlayerState final : public IAutomationLatentCommand
{
public:
	explicit FDelayedPlayerState(FAutomationTestBase* InTest) : Test(InTest)
	{
		Instance = NewObject<UGameInstance>(GEngine);
		Instance->AddToRoot();
		Instance->InitializeStandalone();
		World = Instance->GetWorld();
		Viewport = NewObject<UGameViewportClient>(GEngine);
		Instance->GetWorldContext()->GameViewport = Viewport;
		Viewport->Init(*Instance->GetWorldContext(), Instance, false);
		Scene = MakeShared<FSceneViewport>(Viewport, SNew(SViewport));
		Viewport->Viewport = Scene.Get();
		FString Error;
		Player = Instance->CreateLocalPlayer(0, Error, false);
		World->InitializeActorsForPlay(FURL());
		Profile = Instance->GetSubsystem<UPDProfileSubsystem>();
		UClass* ControllerClass = LoadClass<APDPlayerController>(nullptr, TEXT("/Game/PADO/Player/BP_PADOPlayerController.BP_PADOPlayerController_C"));
		Controller = World->SpawnActor<APDPlayerController>(ControllerClass);
		Controller->SetPlayer(Player);
		Controller->PlayerState = nullptr;
		Owner = TEXT("ArcCheckpoint_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UPDProfileSubsystem::MakeSlotName(Owner, TEXT("deferred"), File);
	}
	~FDelayedPlayerState()
	{
		const bool bCanRemoveFile = Profile && !Profile->IsBusy();
		World->EndPlay(EEndPlayReason::Quit);
		Instance->Shutdown();
		Viewport->Viewport = nullptr;
		Scene.Reset();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
		if (bCanRemoveFile) UGameplayStatics::DeleteGameInSlot(File, 0);
	}
	bool Update() override
	{
		if (FPlatformTime::Seconds() - Started > 20.)
		{
			Test->AddError(TEXT("Checkpoint did not save after PlayerState arrived"));
			return true;
		}
		if (Stage == 0)
		{
			FString Error;
			if (!Test->TestTrue(TEXT("Isolated profile created"), Profile->CreateProfile(Owner, TEXT("deferred"), Error))) return true;
			Checkpoint.SessionId = FGuid::NewGuid();
			Checkpoint.ProfileId = Profile->GetProfile().ProfileId;
			Checkpoint.ResultId = FGuid::NewGuid();
			Checkpoint.ActiveRaidId = FGuid::NewGuid();
			Checkpoint.Sequence = 1;
			Checkpoint.NPCProgress = Profile->GetProfile().NPCProgress;
			// Deliver the same native RPC entry points as a network message, without a PlayerState channel yet.
			struct FSyncArgs { FGuid SessionId; TArray<FPDServiceCheckpointReceipt> Receipts; } Sync{Checkpoint.SessionId, {}};
			UFunction* SyncFunction = Controller->FindFunction(TEXT("ClientSyncNPCProfileReceipts"));
			UFunction* SaveFunction = Controller->FindFunction(TEXT("ClientSaveProfileCheckpoint"));
			if (!Test->TestNotNull(TEXT("Session sync entry"), SyncFunction) || !Test->TestNotNull(TEXT("Checkpoint entry"), SaveFunction)) return true;
			Controller->ProcessEvent(SyncFunction, &Sync);
			struct FSaveArgs { FPDProfileCheckpoint Checkpoint; bool bRaidExtraction; } Save{Checkpoint, false};
			RevisionBefore = Profile->GetProfile().ProfileRevision;
			Controller->ProcessEvent(SaveFunction, &Save);
			Test->TestFalse(TEXT("No file save before validator replication"), Profile->IsBusy());
			Test->TestFalse(TEXT("No unvalidated active raid"), Profile->GetProfile().ActiveRaidId.IsValid());
			Test->TestEqual(TEXT("No partial profile commit"), Profile->GetProfile().ProfileRevision, RevisionBefore);
			ArrivesAt = FPlatformTime::Seconds() + .3;
			Stage = 1;
		}
		else if (Stage == 1 && FPlatformTime::Seconds() >= ArrivesAt)
		{
			Controller->PlayerState = World->SpawnActor<APDPlayerState>();
			Controller->PlayerState->SetOwner(Controller);
			Stage = 2;
		}
		else if (Stage == 2 && Profile->GetProfile().ActiveRaidId == Checkpoint.ActiveRaidId && !Profile->IsBusy())
		{
			Test->TestFalse(TEXT("Checkpoint reached disk"), Profile->IsDirty());
			Test->TestTrue(TEXT("Real profile file exists"), UGameplayStatics::DoesSaveGameExist(File, 0));
			Test->TestEqual(TEXT("Checkpoint committed once"), Profile->GetProfile().ProfileRevision, RevisionBefore + 1);
			return true;
		}
		return false;
	}
private:
	FAutomationTestBase* Test;
	UGameInstance* Instance = nullptr;
	UWorld* World = nullptr;
	UGameViewportClient* Viewport = nullptr;
	ULocalPlayer* Player = nullptr;
	APDPlayerController* Controller = nullptr;
	UPDProfileSubsystem* Profile = nullptr;
	TSharedPtr<FSceneViewport> Scene;
	FPDProfileCheckpoint Checkpoint;
	FString Owner, File;
	int64 RevisionBefore = 0;
	int32 Stage = 0;
	double Started = FPlatformTime::Seconds();
	double ArrivesAt = 0.;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileCheckpointReplicationTest, "PADO.Core.ProfileSync.CheckpointBeforePlayerState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDProfileCheckpointReplicationTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDProfileCheckpointReplicationTests::FDelayedPlayerState(this));
	return true;
}

#endif
