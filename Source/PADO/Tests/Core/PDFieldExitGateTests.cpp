#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Raid/PDFieldExitGate.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFieldExitGateTest, "PADO.Core.Raid.FieldExitGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFieldExitGateTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	APDFieldExitGate* Gate = World->SpawnActor<APDFieldExitGate>();
	ATPSCharacterBase* Pawn = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(320, 185, 90));
	APlayerController* Controller = World->SpawnActor<APlayerController>();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Field gate"), Gate) || !TestNotNull(TEXT("Player"), Pawn)
		|| !TestNotNull(TEXT("Controller"), Controller) || !TestNotNull(TEXT("Console fixture"), Cube))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	Gate->ExitId = TEXT("FieldGate_Test");
	Gate->ConsoleHousing->SetMobility(EComponentMobility::Movable);
	Gate->ConsoleHousing->SetStaticMesh(Cube);
	Gate->ConsoleHousing->SetRelativeLocation(FVector(308, 63, 70));
	Gate->PushCap->SetRelativeLocation(FVector(308, 90, 123));
	Gate->Rotor->SetRelativeLocation(FVector(0, 0, 206));
	Gate->LockA->SetRelativeLocation(FVector(223.5, 49.6, 206));
	Gate->LockB->SetRelativeLocation(FVector(0, 49.6, 429.5));
	Gate->LockC->SetRelativeLocation(FVector(-223.5, 49.6, 206));
	Controller->Possess(Pawn);
	Pawn->GetCharacterMovement()->DisableMovement();
	World->GetWorldSettings()->NotifyBeginPlay();

	const auto Move = [&](const FVector& Location)
	{
		Pawn->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
		Pawn->GetCapsuleComponent()->UpdateOverlaps();
		Gate->Tick(.016f);
	};
	const auto Cross = [&](const double X)
	{
		Move(FVector(X, 75, 105));
		Move(FVector(X, -32, 105));
	};
	const auto AdvanceGate = [&](const int32 Steps)
	{
		// Advance the fixture clock and tick the gate without running unrelated actors.
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			World->Tick(LEVELTICK_TimeOnly, .2f);
			Gate->Tick(.2f);
		}
	};
	FPDInteractionContextStruct Input;
	Input.Instigator = Pawn;
	Input.AimedComponent = Gate->ConsoleHousing;
	Cross(0);
	TestFalse(TEXT("Closed portal does not track a stay"), Gate->IsPlayerInside(Controller));
	TestFalse(TEXT("Cannot activate at the gate center away from the console"), Gate->Interact_Implementation(Input));
	Move(FVector(320, 185, 90));
	Input.AimedComponent = Gate->Housing;
	TestFalse(TEXT("Aiming at the gate frame is not a console press"), Gate->CanInteract_Implementation(Input));
	Input.AimedComponent = Gate->ConsoleHousing;
	TestTrue(TEXT("Player can activate the console"), Gate->Interact_Implementation(Input));
	TestTrue(TEXT("Activation enables ticking for the sequence"), Gate->IsActorTickEnabled());
	TestFalse(TEXT("Activation cannot be restarted during the cycle"), Gate->Interact_Implementation(Input));
	Cross(0);
	TestFalse(TEXT("Charging portal does not track a stay"), Gate->IsPlayerInside(Controller));

	AdvanceGate(25);
	TestTrue(TEXT("Gate opens after the mechanism sequence"), Gate->IsGateOpen());
	TestTrue(TEXT("Player capsule can overlap the gate volume"),
		Gate->ExtractionBox->IsOverlappingComponent(Pawn->GetCapsuleComponent()));
	TestFalse(TEXT("Standing behind the gate when it opens is not traversal"), Gate->IsPlayerInside(Controller));
	Move(FVector(0, 55, 105));
	TestFalse(TEXT("Crossing from back to front does not count"), Gate->IsPlayerInside(Controller));
	Cross(203);
	TestFalse(TEXT("A crossing outside the circular aperture is rejected"), Gate->IsPlayerInside(Controller));
	Cross(0);
	TestTrue(TEXT("Passing through the open aperture starts the usual stay"), Gate->IsPlayerInside(Controller));
	TestTrue(TEXT("The existing timer is scheduled for the crossing"), Gate->GetPlayerEndServerTime(Controller) > 0.0);
	PDTestWorldUtils::AdvanceTimers(*World, .05f);
	TestEqual(TEXT("Existing stay completes through its timer"), Gate->GetPlayerEndServerTime(Controller), 0.0);
	TestTrue(TEXT("Completed stay is retained until departure"), Gate->IsPlayerInside(Controller));
	Move(FVector(0, -320, 105));
	TestFalse(TEXT("Leaving releases the existing stay record"), Gate->IsPlayerInside(Controller));

	AdvanceGate(100);
	TestFalse(TEXT("Gate closes after its open window"), Gate->IsGateOpen());
	TestTrue(TEXT("Gate returns to its ready state"), Gate->ActivationTime < 0.0);
	TestFalse(TEXT("Idle gate stops ticking"), Gate->IsActorTickEnabled());
	Cross(0);
	TestFalse(TEXT("Crossing after closing does not count"), Gate->IsPlayerInside(Controller));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
