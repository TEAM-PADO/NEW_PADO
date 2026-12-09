#include "UI/FrontEnd/PDFrontEndGateScene.h"

#include "Camera/CameraComponent.h"
#include "Core/Raid/PDFieldExitGate.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

APDFrontEndGateScene::APDFrontEndGateScene()
{
	PrimaryActorTick.bCanEverTick = true;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	SetRootComponent(Camera);
}

void APDFrontEndGateScene::BeginPlay()
{
	Super::BeginPlay();
	BaseRotation = Camera->GetRelativeRotation();
	CurrentTime = TargetTime = 0.f;
	CurrentCharge = TargetCharge = 0.f;
}

bool APDFrontEndGateScene::NotifyMenuPage(const UObject* WorldContext, const FName Page)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	TActorIterator<APDFrontEndGateScene> It(World);
	if (!World || !It)
	{
		return false;
	}
	// 게임 시작(데이터 선택 화면)은 회전 정렬, 데이터를 고른 뒤는 결합, 방 만들기·참가(비밀번호 입력 포함)는 램프 충전이다.
	const bool bRoomPage = Page == TEXT("Create") || Page == TEXT("Join") || Page == TEXT("Password");
	const float Time = bRoomPage || Page == TEXT("Multi") ? It->EngagedTime : Page == TEXT("Start") ? It->AlignedTime : 0.f;
	It->TargetTime = FMath::Min(Time, APDFieldExitGate::GetPreviewPoseEndTime());
	It->TargetCharge = bRoomPage ? 1.f : 0.f;
	return true;
}

void APDFrontEndGateScene::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	if (Controller && Controller->GetViewTarget() != this)
	{
		Controller->SetViewTarget(this);
	}

	// 차원문이 레벨 인스턴스로 늦게 들어와도 찾을 수 있게 매 틱 확인한다.
	if (!Gate)
	{
		TActorIterator<APDFieldExitGate> It(GetWorld());
		Gate = It ? *It : nullptr;
	}
	CurrentTime = FMath::FInterpConstantTo(CurrentTime, TargetTime, DeltaSeconds, TargetTime >= CurrentTime ? 1.f : RewindRate);
	const float ChargeRate = (TargetCharge >= CurrentCharge ? 1.f : RewindRate) / LampFillSeconds;
	CurrentCharge = FMath::FInterpConstantTo(CurrentCharge, TargetCharge, DeltaSeconds, ChargeRate);
	if (Gate)
	{
		Gate->ApplyPreviewPose(CurrentTime, CurrentCharge);
	}

	// 화면 가운데가 0, 가장자리가 ±1이다.
	FVector2D Target = FVector2D::ZeroVector;
	float MouseX = 0.f, MouseY = 0.f;
	int32 SizeX = 0, SizeY = 0;
	if (Controller && Controller->GetMousePosition(MouseX, MouseY))
	{
		Controller->GetViewportSize(SizeX, SizeY);
		if (SizeX > 0 && SizeY > 0)
		{
			Target = FVector2D(FMath::Clamp(MouseX / SizeX * 2.f - 1.f, -1.f, 1.f), FMath::Clamp(MouseY / SizeY * 2.f - 1.f, -1.f, 1.f));
		}
	}
	ParallaxOffset = FMath::Vector2DInterpTo(ParallaxOffset, Target, DeltaSeconds, ParallaxInterpSpeed);
	Camera->SetRelativeRotation(BaseRotation + FRotator(-ParallaxOffset.Y * ParallaxDegrees.Y, ParallaxOffset.X * ParallaxDegrees.X, 0.f));
}
