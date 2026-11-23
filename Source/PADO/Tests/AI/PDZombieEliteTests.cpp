#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AI/Zombie/Elite/PDZombieElite.h"
#include "AI/Zombie/Elite/PDZombieThrownComponent.h"
#include "AI/Zombie/Animation/PDZombieAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieEliteReservationTest,
    "PADO.AI.Zombie.EliteReservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieEliteReservationTest::RunTest(const FString& Parameters)
{
    FWorldContext* Context = nullptr;
    UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
    if (!TestNotNull(TEXT("World"), World)) return false;
    const FTransform Transform(FVector(0.0f, 0.0f, 150.0f));
    auto Spawn = [&](UClass* Class) -> APDZombie*
    {
        APDZombie* Zombie = World->SpawnActorDeferred<APDZombie>(Class, Transform, nullptr, nullptr,
            ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if (!Zombie) return nullptr;
        Zombie->AutoPossessAI = EAutoPossessAI::Disabled;
        Zombie->FinishSpawning(Transform);
        Zombie->DispatchBeginPlay();
        return Zombie;
    };
    APDZombie* Donor = Spawn(APDZombie::StaticClass());
    APDZombie* Carrier = Spawn(APDZombieElite::StaticClass());
    APDZombie* Other = Spawn(APDZombieElite::StaticClass());
    if (!Donor || !Carrier || !Other)
    {
        AddError(TEXT("Could not spawn zombies"));
        PDTestWorldUtils::DestroyTestWorld(World);
        return false;
    }
    auto* Payload = NewObject<UPDZombieThrownComponent>(Donor);
    Donor->AddInstanceComponent(Payload);
    Payload->RegisterComponent();
    const auto InitialMode = Donor->GetCharacterMovement()->MovementMode;
    TestFalse(TEXT("Cannot reserve self"), Payload->Reserve(*Donor));
    TestTrue(TEXT("Living zombie can be reserved"), Payload->Reserve(*Carrier));
    TestFalse(TEXT("Second carrier cannot reserve same zombie"), Payload->Reserve(*Other));
    TestEqual(TEXT("Reserved zombie cannot move"), Donor->GetCharacterMovement()->MovementMode.GetValue(), MOVE_None);
    Payload->Release();
    TestFalse(TEXT("Cancellation frees reservation"), Payload->IsReserved());
    TestEqual(TEXT("Cancellation restores movement"), Donor->GetCharacterMovement()->MovementMode.GetValue(), InitialMode.GetValue());
    TestTrue(TEXT("Can reserve again"), Payload->Reserve(*Other));
    TestTrue(TEXT("Can attach held zombie"), Payload->Hold());
    TestTrue(TEXT("Can launch held zombie"), Payload->Launch(FVector(1000.0f, 0.0f, 400.0f), 25.0f, 2.0f));
    TestTrue(TEXT("Flying phase"), Payload->GetPhase() == EPDZombieThrownPhase::Flying);
    TestNull(TEXT("Launch detaches actor"), Donor->GetAttachParentActor());
    Payload->Release();
    TestTrue(TEXT("Collision restored"), Donor->GetCapsuleComponent()->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
    TestFalse(TEXT("Reservation released"), Payload->IsReserved());
    PDTestWorldUtils::DestroyTestWorld(World);

    // Flight timing: the flip is one steady turn that ends when the arc comes down.
    TestEqual(TEXT("Up and back to the same height"), UPDZombieThrownComponent::ComputeFlightSeconds(0.0f, 400.0f, 0.0f, 980.0f), 800.0f / 980.0f, 0.001f);
    TestEqual(TEXT("Dropped from 1 m"), UPDZombieThrownComponent::ComputeFlightSeconds(100.0f, 0.0f, 0.0f, 980.0f), FMath::Sqrt(200.0f / 980.0f), 0.001f);
    TestEqual(TEXT("Never reaches a higher floor"), UPDZombieThrownComponent::ComputeFlightSeconds(0.0f, 100.0f, 1000.0f, 980.0f), 0.0f);
    const float MaxSpin = FMath::DegreesToRadians(650.0f);
    TestEqual(TEXT("Half the flight is half a turn"), UPDZombieThrownComponent::ComputeFlightSpin(0.4f, 0.8f, MaxSpin), PI, 0.001f);
    TestEqual(TEXT("One full turn at most"), UPDZombieThrownComponent::ComputeFlightSpin(0.9f, 0.8f, MaxSpin), UE_TWO_PI, 0.001f);
    TestEqual(TEXT("A short flight spins at the capped rate"), UPDZombieThrownComponent::ComputeFlightSpin(0.2f, 0.3f, MaxSpin), MaxSpin * 0.2f, 0.001f);
    TestEqual(TEXT("No turn before the launch"), UPDZombieThrownComponent::ComputeFlightSpin(0.0f, 0.8f, MaxSpin), 0.0f);

    // Carrying: the body faces the target while the legs walk any way, except when it heads away from the target.
    const FVector North(0.0, 1000.0, 0.0);
    TestEqual(TEXT("Standing faces the target"), APDZombieElite::ComputeCarryFacingYaw(FVector::ZeroVector, North, 0.0f, false), 90.0f, 0.01f);
    TestEqual(TEXT("Walking sideways still faces the target"), APDZombieElite::ComputeCarryFacingYaw(FVector(400.0, 0.0, 0.0), North, 0.0f, false), 90.0f, 0.01f);
    TestEqual(TEXT("Walking away faces the walk"), APDZombieElite::ComputeCarryFacingYaw(FVector(0.0, -400.0, 0.0), North, 0.0f, false), -90.0f, 0.01f);
    TestEqual(TEXT("Throwing faces the target even walking away"), APDZombieElite::ComputeCarryFacingYaw(FVector(0.0, -400.0, 0.0), North, 0.0f, true), 90.0f, 0.01f);
    TestEqual(TEXT("No target: keeps its yaw"), APDZombieElite::ComputeCarryFacingYaw(FVector::ZeroVector, FVector::ZeroVector, 33.0f, false), 33.0f, 0.01f);
    // Thrown zombie arc: launched at the given angle it passes through the aim point after the returned time.
    const FVector From(0.0, 0.0, 200.0);
    const FVector ToRoof(1000.0, 300.0, 450.0);
    FVector ArcVelocity;
    float ArcSeconds = 0.0f;
    TestTrue(TEXT("30 deg arc to a roof exists"), APDZombieElite::ComputeAngledThrowVelocity(From, ToRoof, 30.0f, 980.0f, ArcVelocity, ArcSeconds));
    const FVector Landed = From + ArcVelocity * ArcSeconds - FVector(0.0, 0.0, 0.5 * 980.0 * ArcSeconds * ArcSeconds);
    TestTrue(TEXT("Arc passes through the aim point"), Landed.Equals(ToRoof, 1.0));
    TestEqual(TEXT("Launched at 30 deg"), FMath::RadiansToDegrees(FMath::Atan2(ArcVelocity.Z, ArcVelocity.Size2D())), 30.0, 0.01);
    TestFalse(TEXT("Too high for a flat angle"), APDZombieElite::ComputeAngledThrowVelocity(From, FVector(300.0, 0.0, 600.0), 30.0f, 980.0f, ArcVelocity, ArcSeconds));
    // Leading a moving target: its ground velocity over the flight (capped), then a little farther along the throw.
    const FVector Aimed = APDZombieElite::ComputeLeadAim(FVector(1000.0, 0.0, 100.0), FVector(0.0, 300.0, 50.0), 1.0f, 1.0f, 400.0f, 0.0f, FVector::ZeroVector);
    TestTrue(TEXT("Leads by velocity x flight time on the ground"), Aimed.Equals(FVector(1000.0, 300.0, 100.0), 0.01));
    const FVector Capped = APDZombieElite::ComputeLeadAim(FVector(1000.0, 0.0, 100.0), FVector(0.0, 600.0, 0.0), 1.0f, 1.0f, 400.0f, 0.0f, FVector::ZeroVector);
    TestTrue(TEXT("Lead capped"), Capped.Equals(FVector(1000.0, 400.0, 100.0), 0.01));
    const FVector Past = APDZombieElite::ComputeLeadAim(FVector(1000.0, 0.0, 100.0), FVector::ZeroVector, 1.0f, 1.0f, 400.0f, 50.0f, FVector::ZeroVector);
    TestTrue(TEXT("Standing target: a little past it"), Past.Equals(FVector(1050.0, 0.0, 100.0), 0.01));
    // Carry blend space direction input: right of the body is +.
    const FVector Forward(1.0, 0.0, 0.0);
    TestEqual(TEXT("Forward walk is 0"), UPDZombieAnimInstance::ComputeMoveDirection(FVector(300.0, 0.0, 0.0), Forward), 0.0f, 0.01f);
    TestEqual(TEXT("Right walk is +90"), UPDZombieAnimInstance::ComputeMoveDirection(FVector(0.0, 300.0, 0.0), Forward), 90.0f, 0.01f);
    TestEqual(TEXT("Left walk is -90"), UPDZombieAnimInstance::ComputeMoveDirection(FVector(0.0, -300.0, 0.0), Forward), -90.0f, 0.01f);
    TestEqual(TEXT("Backward walk is 180"), FMath::Abs(UPDZombieAnimInstance::ComputeMoveDirection(FVector(-300.0, 0.0, 0.0), Forward)), 180.0f, 0.01f);
    TestEqual(TEXT("Standing is 0"), UPDZombieAnimInstance::ComputeMoveDirection(FVector(0.2, 0.0, 0.0), Forward), 0.0f, 0.01f);
    return true;
}

#endif
