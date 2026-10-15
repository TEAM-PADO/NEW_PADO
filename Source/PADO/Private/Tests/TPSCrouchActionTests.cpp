#if WITH_DEV_AUTOMATION_TESTS
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

namespace
{
ATPSCharacterBase* SpawnCrouched(UWorld* World, float X = 0.f)
{
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Body = World->SpawnActor<ATPSCharacterBase>(FVector(X, 0, 100), FRotator::ZeroRotator, Spawn);
    if (Body)
    {
        Body->SetActorTickEnabled(false);
        Body->GetTPSMovement()->SetComponentTickEnabled(false);
        Body->GetTPSMovement()->SetMovementMode(MOVE_Walking);
        Body->SetCrouchIntent(true);
        Body->GetTPSMovement()->Crouch();
    }
    return Body;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSCrouchActionSafetyTest, "PADO.TPS.Movement.CrouchActionSafety",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSCrouchActionSafetyTest::RunTest(const FString& Parameters)
{
    FTestWorldWrapper World;
    if (!World.CreateTestWorld(EWorldType::Game) || !World.BeginPlayInTestWorld()) return false;
    auto* Body = SpawnCrouched(World.GetTestWorld());
    if (!TestNotNull(TEXT("Character"), Body)) return false;
    auto* Move = Body->GetTPSMovement();
    TestTrue(TEXT("Starts physically crouched"), Body->bIsCrouched);
    auto* Ceiling = World.GetTestWorld()->SpawnActor<AActor>();
    auto* Box = NewObject<UBoxComponent>(Ceiling);
    Ceiling->SetRootComponent(Box);
    Box->SetBoxExtent(FVector(200, 200, 10));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetWorldLocation(Body->GetActorLocation() + FVector(0, 0,
        Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 25));
    Box->RegisterComponent();
    TestFalse(TEXT("Blocked stand is refused"), Body->TryExitCrouchForAction());
    TestTrue(TEXT("Blocked stand retains physical posture and toggle"), Body->bIsCrouched && Move->bWantsToCrouch);
    Body->Jump();
    Body->CheckJumpInput(.016f);
    TestTrue(TEXT("Blocked jump retains toggle and ground mode"), Move->bWantsToCrouch && Move->IsMovingOnGround());
    Body->SetSprintIntent(true);
    TestFalse(TEXT("Blocked sprint is refused"), Move->IsSprintingRequested());
    Ceiling->SetActorEnableCollision(false);
    Body->SetSprintIntent(true);
    TestTrue(TEXT("Held refused press does not become a delayed uncrouch"), Body->bIsCrouched && Move->bWantsToCrouch);
    Body->SetSprintIntent(false);
    Body->SetSprintIntent(true);
    TestTrue(TEXT("A new clear sprint press stands and clears the toggle"),
        !Body->bIsCrouched && !Move->bWantsToCrouch && Move->IsSprintingRequested());
    Body->SetCrouchIntent(true);
    Move->Crouch();
    Body->SetSprintIntent(true);
    TestTrue(TEXT("Crouch can be pressed while sprint is already held"), Body->bIsCrouched && Move->bWantsToCrouch);
    Body->SetSprintIntent(false);
    Body->SetSprintIntent(true);
    TestFalse(TEXT("Repressing sprint clears that later crouch"), Move->bWantsToCrouch);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSCrouchJumpReplayTest, "PADO.TPS.Movement.CrouchJumpReplay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSCrouchJumpReplayTest::RunTest(const FString& Parameters)
{
    FTestWorldWrapper World;
    if (!World.CreateTestWorld(EWorldType::Game) || !World.BeginPlayInTestWorld()) return false;
    auto* Local = SpawnCrouched(World.GetTestWorld());
    auto* Server = SpawnCrouched(World.GetTestWorld(), 1000);
    if (!TestNotNull(TEXT("Local"), Local) || !TestNotNull(TEXT("Server"), Server)) return false;
    Local->Jump();
    Local->CheckJumpInput(.016f);
    TestTrue(TEXT("Local crouch jump starts immediately standing"),
        !Local->bIsCrouched && !Local->GetTPSMovement()->bWantsToCrouch
        && Local->GetTPSMovement()->IsFalling() && Local->GetVelocity().Z > 0.f);
    // Match a saved move whose jump press was already restored. A fresh server
    // edge invokes virtual Jump() during flag decoding; replay need not do so.
    Server->ACharacter::Jump();
    Server->GetTPSMovement()->UpdateFromCompressedFlags(FSavedMove_Character::FLAG_JumpPressed);
    TestTrue(TEXT("Received flags precede physical uncrouch"), Server->bIsCrouched && !Server->GetTPSMovement()->bWantsToCrouch);
    Server->CheckJumpInput(.016f);
    TestTrue(TEXT("Server/replay jumps in the same move"),
        !Server->bIsCrouched && Server->GetTPSMovement()->IsFalling() && Server->GetVelocity().Z > 0.f);
    return true;
}
#endif
