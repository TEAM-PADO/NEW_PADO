#if WITH_DEV_AUTOMATION_TESTS

#include "UI/FrontEnd/PDFrontEndGateScene.h"

#include "Components/StaticMeshComponent.h"
#include "Core/Raid/PDFieldExitGate.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFrontEndGateSceneTest, "PADO.UI.FrontEnd.GateScene",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
	float GetData(const UPrimitiveComponent* Component)
	{
		const TArray<float>& Data = Component->GetCustomPrimitiveData().Data;
		return Data.IsValidIndex(0) ? Data[0] : 0.f;
	}
}

bool FPDFrontEndGateSceneTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	TestFalse(TEXT("No scene means the menu keeps its image background"),
		APDFrontEndGateScene::NotifyMenuPage(World, TEXT("Start")));

	APDFieldExitGate* Gate = World->SpawnActor<APDFieldExitGate>();
	APDFrontEndGateScene* Scene = World->SpawnActor<APDFrontEndGateScene>();
	if (!TestNotNull(TEXT("Gate"), Gate) || !TestNotNull(TEXT("Scene"), Scene))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Gate->Rotor->SetRelativeLocation(FVector(0, 0, 206));
	Gate->LockA->SetRelativeLocation(FVector(223.5, 49.6, 206));
	Scene->Gate = Gate;
	World->GetWorldSettings()->NotifyBeginPlay();
	TestTrue(TEXT("Alignment finishes before the locks engage"), Scene->AlignedTime < Scene->EngagedTime);
	TestTrue(TEXT("The menu never opens the passage"), Scene->EngagedTime <= APDFieldExitGate::GetPreviewPoseEndTime());

	const FRotator RotorRest = Gate->Rotor->GetRelativeRotation();
	const FVector LockRest = Gate->LockA->GetRelativeLocation();
	auto ShowPage = [&](const TCHAR* Page)
	{
		TestTrue(TEXT("Scene reports itself to the menu"), APDFrontEndGateScene::NotifyMenuPage(World, Page));
		for (int32 Step = 0; Step < 600; ++Step)
		{
			Scene->Tick(.016f);
		}
	};

	// Game start aligns the rotor only; choosing a profile then engages the locks; the lamps stay dark.
	ShowPage(TEXT("Start"));
	TestTrue(TEXT("Game start aligns the rotor"), !Gate->Rotor->GetRelativeRotation().Equals(RotorRest, .1));
	TestTrue(TEXT("Locks wait for a profile"), Gate->LockA->GetRelativeLocation().Equals(LockRest, .1));
	TestEqual(TEXT("Lamps stay dark on profile selection"), GetData(Gate->Emitters), 0.f);
	ShowPage(TEXT("Multi"));
	TestTrue(TEXT("Choosing a profile engages the locks"), !Gate->LockA->GetRelativeLocation().Equals(LockRest, .1));
	TestEqual(TEXT("Lamps stay dark on room choice"), GetData(Gate->Emitters), 0.f);

	// Creating or joining a room fills the lamps; the passage stays closed.
	ShowPage(TEXT("Create"));
	TestEqual(TEXT("Lamps fill on create"), GetData(Gate->Emitters), 1.f);
	TestTrue(TEXT("Locks stay engaged"), !Gate->LockA->GetRelativeLocation().Equals(LockRest, .1));
	TestEqual(TEXT("Passage stays closed"), GetData(Gate->TransferSurface), 0.f);
	ShowPage(TEXT("Multi"));
	TestEqual(TEXT("Back from a room drains the lamps"), GetData(Gate->Emitters), 0.f);
	ShowPage(TEXT("Password"));
	TestEqual(TEXT("Lamps fill on password join"), GetData(Gate->Emitters), 1.f);

	ShowPage(TEXT("Start"));
	TestTrue(TEXT("Back to profile selection releases the locks"), Gate->LockA->GetRelativeLocation().Equals(LockRest, .1));
	TestTrue(TEXT("The rotor stays aligned"), !Gate->Rotor->GetRelativeRotation().Equals(RotorRest, .1));
	ShowPage(TEXT("Main"));
	TestEqual(TEXT("Main is dark"), GetData(Gate->Emitters), 0.f);
	TestTrue(TEXT("Back rewinds the rotor"), Gate->Rotor->GetRelativeRotation().Equals(RotorRest, .1));
	TestTrue(TEXT("Back releases the lock"), Gate->LockA->GetRelativeLocation().Equals(LockRest, .1));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
