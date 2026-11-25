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
	UStaticMesh* Membrane = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/PADO/Environment/FieldExit/Gate/SM_FieldGate_Surface.SM_FieldGate_Surface"));
	if (!TestNotNull(TEXT("Field gate"), Gate) || !TestNotNull(TEXT("Player"), Pawn)
		|| !TestNotNull(TEXT("Controller"), Controller) || !TestNotNull(TEXT("Console fixture"), Cube)
		|| !TestNotNull(TEXT("Saved passage mesh"), Membrane))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	Gate->ExitId = TEXT("FieldGate_Test");
	Gate->ConsoleHousing->SetMobility(EComponentMobility::Movable);
	Gate->ConsoleHousing->SetStaticMesh(Cube);
	Gate->TransferSurface->SetStaticMesh(Membrane);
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
	const auto SweepPassage = [&](const double From, const double To)
	{
		Move(FVector(0, From, 105));
		FHitResult Hit;
		Pawn->SetActorLocation(FVector(0, To, 105), true, &Hit);
		Gate->Tick(.016f);
		return Hit;
	};
	const auto AdvanceGate = [&](const int32 Steps, const float StepSeconds = .2f)
	{
		// Advance the fixture clock and tick the gate without running unrelated actors.
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			World->Tick(LEVELTICK_TimeOnly, StepSeconds);
			Gate->Tick(StepSeconds);
		}
	};
	FPDInteractionContextStruct Input;
	Input.Instigator = Pawn;
	Input.AimedComponent = Gate->ConsoleHousing;
	TestTrue(TEXT("The idle gate physically blocks at its solid backing"),
		SweepPassage(120, -120).GetComponent() == Gate->TransferSurface);
	TestTrue(TEXT("The player can enter the recess before reaching the backing"),
		Pawn->GetActorLocation().Y < 0.0);
	TestFalse(TEXT("Closed portal does not track a stay"), Gate->IsPlayerInside(Controller));
	TestFalse(TEXT("Cannot activate at the gate center away from the console"), Gate->Interact_Implementation(Input));
	Move(FVector(320, 185, 90));
	Input.AimedComponent = Gate->Housing;
	TestFalse(TEXT("Aiming at the gate frame is not a console press"), Gate->CanInteract_Implementation(Input));
	Input.AimedComponent = Gate->ConsoleHousing;
	TestTrue(TEXT("Player can activate the console"), Gate->Interact_Implementation(Input));
	TestTrue(TEXT("Activation enables ticking for the sequence"), Gate->IsActorTickEnabled());
	TestFalse(TEXT("Activation cannot be restarted during the cycle"), Gate->Interact_Implementation(Input));
	TestTrue(TEXT("The backing remains solid while charging"),
		SweepPassage(120, -120).GetComponent() == Gate->TransferSurface);
	TestFalse(TEXT("Charging portal does not track a stay"), Gate->IsPlayerInside(Controller));

	const auto PrimitiveValue = [](const UStaticMeshComponent* Mesh)
	{
		const TArray<float>& Data = Mesh->GetCustomPrimitiveData().Data;
		return Data.IsValidIndex(0) ? Data[0] : -1.f;
	};
	const auto Charge = [&]() { return PrimitiveValue(Gate->Emitters); };
	const auto Surface = [&]() { return PrimitiveValue(Gate->TransferSurface); };
	AdvanceGate(21);
	TestTrue(TEXT("The ring is still charging at 4.2 seconds"), Charge() > 0.f && Charge() < 1.f);
	TestEqual(TEXT("The surface stays dark during ring fill"), Surface(), 0.f);
	AdvanceGate(1);
	TestEqual(TEXT("The ring fills before the surface lights"), Charge(), 1.f);
	TestEqual(TEXT("The full ring holds with the surface still dark"), Surface(), 0.f);
	AdvanceGate(2);
	TestTrue(TEXT("The charged ring precedes the teal surface animation"),
		Charge() == 1.f && Surface() > 0.f && Surface() < 1.f);
	AdvanceGate(1, .19f);
	TestFalse(TEXT("Gate is still closed just before five seconds"), Gate->IsGateOpen());
	AdvanceGate(1, .02f);
	TestTrue(TEXT("Gate is open just after five seconds"), Gate->IsGateOpen());
	TestEqual(TEXT("The teal surface is fully active when the gate opens"), Surface(), 1.f);
	TestTrue(TEXT("Player capsule can overlap the gate volume"),
		Gate->ExtractionBox->IsOverlappingComponent(Pawn->GetCapsuleComponent()));
	TestFalse(TEXT("Waiting in the recess when the gate opens does not count"), Gate->IsPlayerInside(Controller));
	TestTrue(TEXT("The solid backing blocks entry from behind even while open"),
		SweepPassage(-135, 100).GetComponent() == Gate->TransferSurface);
	TestTrue(TEXT("The player remains behind the gate"), Pawn->GetActorLocation().Y < -60.0);
	TestFalse(TEXT("Approaching from the rear does not count"), Gate->IsPlayerInside(Controller));
	Cross(203);
	TestFalse(TEXT("A crossing outside the circular aperture is rejected"), Gate->IsPlayerInside(Controller));
	TestTrue(TEXT("While open, the backing still stops a forward capsule"),
		SweepPassage(120, -120).GetComponent() == Gate->TransferSurface);
	TestTrue(TEXT("The capsule reaches the extraction plane before the backing"), Pawn->GetActorLocation().Y < 0.0);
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
	TestTrue(TEXT("The same backing remains after closing"),
		SweepPassage(120, -120).GetComponent() == Gate->TransferSurface);
	TestFalse(TEXT("Entering the recess after closing does not count"), Gate->IsPlayerInside(Controller));

	Gate->ActivationDuration = 10.f;
	Move(FVector(320, 185, 90));
	TestTrue(TEXT("The gate can start with a per-instance duration"), Gate->Interact_Implementation(Input));
	AdvanceGate(44);
	TestEqual(TEXT("The ring fills at the scaled point"), Charge(), 1.f);
	TestEqual(TEXT("The surface waits for the ring with a longer duration"), Surface(), 0.f);
	AdvanceGate(5);
	TestTrue(TEXT("The surface lights just before the configured opening"),
		Surface() > 0.f && Surface() < 1.f);
	AdvanceGate(1, .19f);
	TestFalse(TEXT("The duration override holds the gate closed until ten seconds"), Gate->IsGateOpen());
	AdvanceGate(1, .02f);
	TestTrue(TEXT("The gate opens at the configured time"), Gate->IsGateOpen());
	TestEqual(TEXT("The transfer surface reaches full effect at the configured time"), Surface(), 1.f);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
