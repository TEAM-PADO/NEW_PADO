#if WITH_DEV_AUTOMATION_TESTS

#include "TPSLocomotionAnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSLocomotionAccelerationTest, "PADO.TPS.Locomotion.AccelerationAndBraking",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSLocomotionAccelerationTest::RunTest(const FString&)
{
    UTPSLocomotionAnimInstance* Anim = NewObject<UTPSLocomotionAnimInstance>(NewObject<USkeletalMeshComponent>());
    Anim->TPSState.MaxAcceleration = 1000.f;
    Anim->TPSState.MaxDeceleration = 500.f;
    Anim->CharacterTransform = FTransform(FRotator(0, 90, 0));
    Anim->Velocity = FVector(0, 300, 0);
    Anim->Acceleration = FVector(0, 1000, 0);
    Anim->VelocityAcceleration = FVector(0, 2000, 0);
    TestTrue(TEXT("Acceleration is clamped and converted to actor space"),
        Anim->TPSCalculateRelativeAccelerationAmount().Equals(FVector(1, 0, 0), 1e-5));
    Anim->Acceleration = FVector(0, -1000, 0);
    Anim->VelocityAcceleration = FVector(0, -250, 0);
    TestTrue(TEXT("Braking uses max deceleration instead of max acceleration"),
        Anim->TPSCalculateRelativeAccelerationAmount().Equals(FVector(-0.5, 0, 0), 1e-5));
    Anim->TPSState.MaxDeceleration = 0.f;
    TestTrue(TEXT("A zero limit produces a finite zero value"), Anim->TPSCalculateRelativeAccelerationAmount().IsZero());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSLocomotionLandingTest, "PADO.TPS.Locomotion.LandingThreshold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSLocomotionLandingTest::RunTest(const FString&)
{
    UTPSLocomotionAnimInstance* Anim = NewObject<UTPSLocomotionAnimInstance>(NewObject<USkeletalMeshComponent>());
    Anim->TPSState.bJustLanded = true;
    Anim->TPSState.LandVelocity = FVector(0, 0, -699.99);
    TestTrue(TEXT("Below 700 cm/s is a light landing"), Anim->TPSJustLandedLight());
    TestFalse(TEXT("Light and heavy landing are exclusive"), Anim->TPSJustLandedHeavy());
    Anim->TPSState.LandVelocity.Z = -700;
    TestTrue(TEXT("Exactly 700 cm/s is a heavy landing"), Anim->TPSJustLandedHeavy());
    TestFalse(TEXT("Boundary is excluded from light landings"), Anim->TPSJustLandedLight());
    Anim->TPSState.bJustLanded = false;
    TestFalse(TEXT("A retained landing velocity does not repeat the event"), Anim->TPSJustLandedHeavy());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSLocomotionMotionTest, "PADO.TPS.Locomotion.MotionPredicates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSLocomotionMotionTest::RunTest(const FString&)
{
    UTPSLocomotionAnimInstance* Anim = NewObject<UTPSLocomotionAnimInstance>(NewObject<USkeletalMeshComponent>());
    Anim->Velocity = FVector(300, 0, 0);
    TestFalse(TEXT("Coasting without input is not the sample's Moving state"), Anim->TPSIsMoving());
    Anim->Acceleration = FVector(-1000, 0, 0);
    TestTrue(TEXT("Velocity and input together activate Moving"), Anim->TPSIsMoving());
    TestTrue(TEXT("Opposing input produces a 180 degree turn"), FMath::IsNearlyEqual(FMath::Abs(Anim->TPSGetTrajectoryTurnAngle()), 180.0));
    Anim->Trj_FutureVelocity = FVector(400, 0, 0);
    TestTrue(TEXT("An increase of exactly 100 cm/s starts locomotion"), Anim->TPSIsStarting());
    Anim->CurrentDatabaseTags.Add(TEXT("Pivots"));
    TestFalse(TEXT("Pivot database suppresses the starting predicate"), Anim->TPSIsStarting());
    return true;
}

#endif
