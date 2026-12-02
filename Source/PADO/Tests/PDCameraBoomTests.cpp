#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Camera/CameraComponent.h"
#include "Character/PDCameraBoomComponent.h"
#include "Character/PDPlayerController.h"
#include "Components/BoxComponent.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/CharacterMovementComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDCameraBoomTest, "PADO.Character.CameraBoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 옆벽·뒷벽·문·예측·복귀에서 카메라가 벽을 넘지 않으면서 왕복하지 않는지 확인한다. */
bool FPDCameraBoomTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("카메라 암 시험 월드"), World))
	{
		return false;
	}
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	USpringArmComponent* Boom = Body ? Body->CameraBoom.Get() : nullptr;
	if (!Controller || !Body || !TestNotNull(TEXT("캐릭터가 새 카메라 암을 쓴다"), Cast<UPDCameraBoomComponent>(Boom)))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Controller->Player = NewObject<ULocalPlayer>(GEngine);
	Controller->Possess(Body);
	Controller->SetViewTarget(Body);
	Controller->SetControlRotation(FRotator::ZeroRotator);
	Boom->TargetArmLength = 200.f;
	Boom->SocketOffset = FVector(0.f, 55.f, 65.f);
	const FVector OpenLocation(-200.f, 55.f, 65.f);
	const float FrameSeconds = 1.f / 60.f;

	const auto AddWall = [World](const FVector& Center, const FVector& Extent)
	{
		AActor* Wall = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
		Wall->SetRootComponent(Box);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Ignore);
		Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
		Box->RegisterComponent();
		Wall->SetActorLocation(Center);
		return Box;
	};
	const auto Step = [Body, Boom, FrameSeconds]()
	{
		Boom->TickComponent(FrameSeconds, LEVELTICK_All, nullptr);
		return Body->FollowCamera->GetComponentLocation();
	};
	// 충돌 검사를 껐다 켜면 보간 상태를 버리고 지금 자리에 바로 맞춘다.
	const auto Snap = [Boom, &Step]()
	{
		Boom->bDoCollisionTest = false;
		Step();
		Boom->bDoCollisionTest = true;
		return Step();
	};

	TestTrue(TEXT("막힌 것이 없으면 원래 자리"), Snap().Equals(OpenLocation, 0.1f));
	TestFalse(TEXT("막힌 것이 없으면 보정하지 않음"), Boom->IsCollisionFixApplied());

	// 카메라를 조준 배치로 바꾸는 동안에는 지연이 없어야 한다.
	Boom->TargetArmLength = 50.f;
	TestTrue(TEXT("짧아진 거리를 바로 따름"), FMath::IsNearlyEqual(Step().X, -50.0, 0.1));
	Boom->TargetArmLength = 200.f;
	TestTrue(TEXT("막히지 않았으면 길어진 거리도 바로 따름"), FMath::IsNearlyEqual(Step().X, -200.0, 0.1));

	// 오른쪽 50cm 벽은 어깨 간격만 줄인다.
	UBoxComponent* SideWall = AddWall(FVector(0.f, 60.f, 0.f), FVector(1000.f, 10.f, 500.f));
	const FVector AtSideWall = Snap();
	TestTrue(TEXT("옆벽에서 뒤 거리 유지"), FMath::IsNearlyEqual(AtSideWall.X, -200.0, 1.0));
	TestTrue(TEXT("옆벽을 넘지 않음"), AtSideWall.Y <= 38.0 && AtSideWall.Y > 30.0);
	SideWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 뒤 60cm 벽은 뒤 거리만 줄이고, 카메라가 옆이나 아래로 움직이지 않는다.
	Snap();
	UBoxComponent* BackWall = AddWall(FVector(-70.f, 0.f, 0.f), FVector(10.f, 1000.f, 500.f));
	const FVector AtBackWall = Step();
	TestTrue(TEXT("실제 벽에는 지연 없이 바로 당김"), AtBackWall.X >= -48.0 && AtBackWall.X < -40.0);
	TestTrue(TEXT("뒷벽에서 어깨 간격 유지"), FMath::IsNearlyEqual(AtBackWall.Y, 55.0, 0.1));
	TestTrue(TEXT("뒷벽에서 높이 유지"), FMath::IsNearlyEqual(AtBackWall.Z, 65.0, 0.1));

	// 벽이 사라져도 잠시 그대로 있다가 천천히 돌아간다.
	BackWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FVector Camera = AtBackWall;
	for (int32 Frame = 0; Frame < 12; ++Frame)
	{
		Camera = Step();
	}
	TestTrue(TEXT("0.2초 동안 움직이지 않음"), Camera.Equals(AtBackWall, 0.1f));
	BackWall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TestTrue(TEXT("대기 중 다시 막혀도 움직이지 않음"), Step().Equals(AtBackWall, 0.1f));
	BackWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	double LargestStep = 0.0;
	double LastX = AtBackWall.X;
	bool bNeverMovedIn = true;
	for (int32 Frame = 0; Frame < 300; ++Frame)
	{
		Camera = Step();
		LargestStep = FMath::Max(LargestStep, LastX - Camera.X);
		bNeverMovedIn &= Camera.X <= LastX + 0.01;
		LastX = Camera.X;
	}
	TestTrue(TEXT("복귀 중 앞으로 되돌아오지 않음"), bNeverMovedIn);
	TestTrue(TEXT("한 프레임에 크게 튀지 않음"), LargestStep < 10.0);
	TestTrue(TEXT("결국 원래 자리로 돌아감"), Camera.Equals(OpenLocation, 0.5f));

	// 폭 90cm 문을 지난 뒤에는 뒤 거리를 지키고 어깨 간격을 좁힌다.
	UBoxComponent* DoorRight = AddWall(FVector(-80.f, 545.f, 0.f), FVector(5.f, 500.f, 500.f));
	UBoxComponent* DoorLeft = AddWall(FVector(-80.f, -545.f, 0.f), FVector(5.f, 500.f, 500.f));
	const FVector ThroughDoor = Snap();
	TestTrue(TEXT("문에서 뒤 거리 유지"), FMath::IsNearlyEqual(ThroughDoor.X, -200.0, 3.0));
	TestTrue(TEXT("문틀을 넘지 않고 최소 어깨 간격 유지"), ThroughDoor.Y <= 33.0 && ThroughDoor.Y >= 20.0);
	DoorRight->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DoorLeft->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 벽에 닿기 전에 이동 방향으로 미리 부드럽게 당긴다.
	Snap();
	AddWall(FVector(-260.f, 0.f, 0.f), FVector(10.f, 1000.f, 500.f));
	TestTrue(TEXT("서 있으면 닿지 않은 벽에 당기지 않음"), Step().Equals(OpenLocation, 0.1f));
	Body->GetCharacterMovement()->Velocity = FVector(-400.f, 0.f, 0.f);
	const FVector Predicted = Step();
	TestTrue(TEXT("벽으로 물러나면 닿기 전에 당김"), Predicted.X > OpenLocation.X + 1.0);
	TestTrue(TEXT("예측은 한 번에 튀지 않음"), Predicted.X < OpenLocation.X + 20.0);
	Body->GetCharacterMovement()->Velocity = FVector::ZeroVector;

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDIndoorCameraTest, "PADO.Character.IndoorCamera",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 실내 고정 뷰를 켜면 짧은 거리와 넓은 화각으로 옮기고, 끄면 원래 뷰로 돌아오는지 확인한다. */
bool FPDIndoorCameraTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ATPSCharacterBase* Body = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World) : nullptr;
	if (!TestNotNull(TEXT("실내 고정 뷰 시험 몸"), Body))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	const auto Settle = [Body]()
	{
		for (int32 Step = 0; Step < 120; ++Step)
		{
			Body->Tick(1.f / 60.f);
		}
	};
	Settle();
	const float NormalArmLength = Body->CameraBoom->TargetArmLength;
	const FVector NormalOffset = Body->CameraBoom->SocketOffset;
	const float NormalFieldOfView = Body->FollowCamera->FieldOfView;
	TestFalse(TEXT("기본은 지금 뷰"), Body->IsIndoorCamera());

	Body->ToggleIndoorCamera();
	Settle();
	TestTrue(TEXT("실내 뷰로 전환됨"), Body->IsIndoorCamera());
	TestTrue(TEXT("실내 뷰의 짧은 거리"), Body->CameraBoom->TargetArmLength < NormalArmLength - 50.f);
	TestTrue(TEXT("실내 뷰도 어깨 높이 유지"), FMath::IsNearlyEqual(Body->CameraBoom->SocketOffset.Z, NormalOffset.Z, 0.5));
	TestTrue(TEXT("실내 뷰의 넓은 화각"), Body->FollowCamera->FieldOfView > NormalFieldOfView + 5.f);

	Body->ToggleIndoorCamera();
	Settle();
	TestTrue(TEXT("끄면 원래 거리"), FMath::IsNearlyEqual(Body->CameraBoom->TargetArmLength, NormalArmLength, 0.5f));
	TestTrue(TEXT("끄면 원래 어깨 위치"), Body->CameraBoom->SocketOffset.Equals(NormalOffset, 0.5f));
	TestTrue(TEXT("끄면 원래 화각"), FMath::IsNearlyEqual(Body->FollowCamera->FieldOfView, NormalFieldOfView, 0.5f));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
