#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Tests/PDTestWorldUtils.h"

// NavMesh 경로 생성 대신 경로 추종의 속도 요청을 직접 넣어 출발/감속을 검증한다.
// 실제 엄폐 지점 도착과 BP 설정은 별도 플레이 검증이 필요하다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyMovementTest, "PADO.AI.RangedEnemy.MovementAcceleration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRangedEnemyMovementTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Movement test world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };

	APDRangedEnemy* Enemy = World->SpawnActorDeferred<APDRangedEnemy>(
		APDRangedEnemy::StaticClass(), FTransform::Identity, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!TestNotNull(TEXT("Ranged enemy"), Enemy)) return false;
	Enemy->AutoPossessAI = EAutoPossessAI::Disabled;
	Enemy->FinishSpawning(FTransform::Identity);
	UCharacterMovementComponent* Movement = Enemy->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);
	TestTrue(TEXT("AI paths use acceleration"), Movement->GetNavMovementProperties()->bUseAccelerationForPaths);
	Movement->MaxWalkSpeed = 500.0f; // 실제 최고 속도는 기존 상태별 설정을 따른다.
	Movement->Velocity = FVector::ZeroVector;

	constexpr float Step = 0.1f;
	const auto Advance = [Movement](bool bMoving) -> float
	{
		if (bMoving) Movement->RequestDirectMove(FVector(Movement->MaxWalkSpeed, 0, 0), false);
		Movement->CalcVelocity(Step, Movement->GroundFriction, false, Movement->GetMaxBrakingDeceleration());
		return static_cast<float>(Movement->Velocity.Size2D());
	};
	const float StartSpeed = Advance(true);
	TestTrue(TEXT("First movement update accelerates without snapping to maximum"), StartSpeed > 0.f && StartSpeed < 500.f);
	float PreviousSpeed = StartSpeed;
	for (int32 I = 0; I < 4; ++I)
	{
		const float Speed = Advance(true);
		TestTrue(TEXT("Movement accelerates monotonically within the speed limit"), Speed > PreviousSpeed && Speed <= 500.f);
		PreviousSpeed = Speed;
	}
	TestTrue(TEXT("Still accelerating after half a second"), PreviousSpeed < 500.f);
	Advance(true);
	TestEqual(TEXT("Reaches the existing cover speed after acceleration"), Advance(true), 500.f);

	Movement->StopActiveMovement(); // 속도를 즉시 지우지 않고 이동 요청만 해제한다.
	const float BrakingSpeed = Advance(false);
	TestTrue(TEXT("Releasing movement decelerates without snapping to zero"), BrakingSpeed > 0.f && BrakingSpeed < 500.f);
	for (int32 I = 0; I < 4; ++I) Advance(false);
	TestTrue(TEXT("Braking brings the enemy to rest"), Movement->Velocity.IsNearlyZero());

	Movement->MaxWalkSpeed = 150.f;
	TestTrue(TEXT("Slower movement also accelerates from rest"), Advance(true) < 150.f);
	TestEqual(TEXT("Acceleration respects a slower state's speed limit"), Advance(true), 150.f);
	Movement->StopActiveMovement();
	return true;
}

#endif
