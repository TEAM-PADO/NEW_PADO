#if WITH_DEV_AUTOMATION_TESTS

#include "TPSCharacterMovementComponent.h"

#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSMovementIntentPolicyTest,
	"PADO.TPS.Movement.IntentPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSMovementIntentPolicyTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UTPSCharacterMovementComponent> Movement(NewObject<UTPSCharacterMovementComponent>());
	Movement->MovementMode = MOVE_Walking;
	Movement->WalkingSpeed = 160.f;
	Movement->RunningSpeed = 400.f;
	Movement->SprintingSpeed = 650.f;
	Movement->AimingSpeed = 220.f;
	Movement->RotationRate.Yaw = 720.f;

	TestEqual(TEXT("Default locomotion uses running speed"), Movement->GetMaxSpeed(), 400.f);
	TestTrue(TEXT("Native crouch is enabled"), Movement->GetNavAgentPropertiesRef().bCanCrouch);
	Movement->SetWantsToSprint(true);
	TestEqual(TEXT("Sprint input selects sprint speed"), Movement->GetMaxSpeed(), 650.f);

	Movement->SetWantsToAim(true);
	TestTrue(TEXT("Aim preserves held sprint input"), Movement->IsSprintingRequested());
	TestFalse(TEXT("Aim suppresses effective sprint"), Movement->IsSprinting());
	TestEqual(TEXT("Aim selects aim speed"), Movement->GetMaxSpeed(), 220.f);
	TestFalse(TEXT("Aiming does not rotate toward movement"), Movement->bOrientRotationToMovement);
	TestTrue(TEXT("Aiming uses controller desired rotation"), Movement->bUseControllerDesiredRotation);
	TestEqual(TEXT("Aiming turns at the raised-weapon rate"), Movement->RotationRate.Yaw, 1440.0);

	Movement->SetWantsToWalk(true);
	TestEqual(TEXT("Walking while aiming never speeds the character up"), Movement->GetMaxSpeed(), 160.f);
	Movement->SetWantsToAim(false);
	TestEqual(TEXT("Walk suppresses sprint until released"), Movement->GetMaxSpeed(), 160.f);
	Movement->SetWantsToWalk(false);
	TestEqual(TEXT("Releasing aim and walk restores held sprint"), Movement->GetMaxSpeed(), 650.f);
	TestTrue(TEXT("Free locomotion rotates toward movement"), Movement->bOrientRotationToMovement);
	TestFalse(TEXT("Free locomotion ignores controller desired rotation"), Movement->bUseControllerDesiredRotation);
	TestEqual(TEXT("Releasing aim restores the authored free turn rate"), Movement->RotationRate.Yaw, 720.0);

	Movement->MovementMode = MOVE_Falling;
	TestEqual(TEXT("Air control retains the selected horizontal speed limit"), Movement->GetMaxSpeed(), 650.f);
	Movement->MovementMode = MOVE_Swimming;
	Movement->MaxSwimSpeed = 280.f;
	TestEqual(TEXT("Swimming retains the native movement mode limit"), Movement->GetMaxSpeed(), 280.f);
	Movement->MovementMode = MOVE_None;
	TestEqual(TEXT("Disabled movement cannot move despite sprint intent"), Movement->GetMaxSpeed(), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSMovementCompressedIntentTest,
	"PADO.TPS.Movement.CompressedIntent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSMovementCompressedIntentTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UTPSCharacterMovementComponent> Movement(NewObject<UTPSCharacterMovementComponent>());
	Movement->MovementMode = MOVE_Walking;
	const uint8 SprintAndAim = FSavedMove_Character::FLAG_Custom_1 | FSavedMove_Character::FLAG_Custom_2;
	Movement->UpdateFromCompressedFlags(SprintAndAim);
	TestTrue(TEXT("Server decoding retains sprint input while aiming"), Movement->IsSprintingRequested());
	TestTrue(TEXT("Server decoding enables aim"), Movement->IsAiming());
	TestFalse(TEXT("Server decoding applies the same sprint suppression"), Movement->IsSprinting());
	TestTrue(TEXT("Server decoding also changes the rotation policy"), Movement->bUseControllerDesiredRotation);
	TestEqual(TEXT("Server moves use the same aiming turn rate"), Movement->RotationRate.Yaw, 1440.0);
	Movement->UpdateFromCompressedFlags(SprintAndAim);

	Movement->UpdateFromCompressedFlags(FSavedMove_Character::FLAG_Custom_1);
	TestFalse(TEXT("An absent aim bit releases aim"), Movement->IsAimingRequested());
	TestTrue(TEXT("The next move resumes held sprint"), Movement->IsSprinting());
	TestEqual(TEXT("Repeated aim moves do not replace the free turn rate"), Movement->RotationRate.Yaw, 540.0);

	Movement->UpdateFromCompressedFlags(FSavedMove_Character::FLAG_Custom_0);
	TestTrue(TEXT("Custom 0 carries walk input"), Movement->IsWalkingRequested());
	TestFalse(TEXT("An absent sprint bit releases sprint"), Movement->IsSprintingRequested());

	// Jump, crouch, the engine's reserved bits and Custom 3 must not alias these intents.
	Movement->UpdateFromCompressedFlags(0x8f);
	TestFalse(TEXT("Other compressed bits do not enable walking"), Movement->IsWalkingRequested());
	TestFalse(TEXT("Other compressed bits do not enable sprinting"), Movement->IsSprintingRequested());
	TestFalse(TEXT("Other compressed bits do not enable aiming"), Movement->IsAimingRequested());
	return true;
}

#endif
