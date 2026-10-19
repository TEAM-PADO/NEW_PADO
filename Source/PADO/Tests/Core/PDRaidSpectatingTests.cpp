#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Character/PDPlayerController.h"
#include "Character/PDHealthComponent.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "TPSCharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidSpectatingTest, "PADO.Core.Raid.Spectating",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 기존 관전·소유 관계·엔진 카메라를 사용해 결과 전환과 대상 재선택을 검증합니다. */
bool FPDRaidSpectatingTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("관전 시험 월드"), World))
	{
		return false;
	}
	APDRaidGameMode* Mode = World->SpawnActor<APDRaidGameMode>();
	APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
	if (!Mode || !State)
	{
		AddError(TEXT("관전 시험 규칙 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Mode->GameState = State;
	World->SetGameState(State);
	/** 엔진의 다음·이전 관전 RPC도 실제 시험 GameMode의 CanSpectate를 조회해야 합니다. */
	FObjectProperty* ModeProperty = FindFProperty<FObjectProperty>(UWorld::StaticClass(), TEXT("AuthorityGameMode"));
	if (!TestNotNull(TEXT("엔진 관전 검증용 GameMode 속성"), ModeProperty))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	ModeProperty->SetObjectPropertyValue_InContainer(World, Mode);
	TArray<APDPlayerController*> Players;
	TArray<ATPSCharacterBase*> Bodies;
	TArray<APlayerState*> States;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		APDPlayerController* Player = World->SpawnActor<APDPlayerController>();
		ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(Index * 500.0, 0.0, 0.0));
		if (!Player || !Body || !Body->GetPlayerState() || !Player->PlayerCameraManager)
		{
			AddError(TEXT("관전 시험 참가자 생성 실패"));
			PDTestWorldUtils::DestroyTestWorld(World);
			return false;
		}
		Player->PlayerState = Body->GetPlayerState();
		Player->PlayerState->SetOwner(Player);
		Player->Possess(Body);
		Player->ChangeState(NAME_Playing);
		Players.Add(Player);
		Bodies.Add(Body);
		States.Add(Player->PlayerState);
	}
	/** 엔진의 ViewNext/ViewPrev는 GameState PlayerArray 순서를 기준으로 다음 대상을 계산합니다. */
	State->PlayerArray = States;
	/** 실제 로컬 관전자처럼 표시해 연결 없는 시험 월드에서 클라이언트 RPC가 되돌아오지 않게 합니다. */
	Players[0]->Player = NewObject<ULocalPlayer>(GEngine);
	State->InitializeRaidParticipants(States);
	TestFalse(TEXT("활동 중 플레이어는 관전 요청 불가"), Mode->CanSpectate_Implementation(Players[0], States[1]));
	TestFalse(TEXT("일반 플레이 중에는 관전 입력 분기를 사용하지 않음"), Players[0]->IsRaidSpectating());
	State->BeginExtraction(States[0], TEXT("Exit_Test"), 5.0f, 5.0);
	State->CompleteExtraction(States[0]);
	Mode->EnterSpectating(States[0], true);
	TestTrue(TEXT("탈출자는 엔진 관전 상태"), Players[0]->IsInState(NAME_Spectating));
	TestNull(TEXT("동료에게 빙의하지 않고 기존 몸만 분리"), Players[0]->GetPawn());
	TestTrue(TEXT("기존 탈출 몸 숨김 유지"), Bodies[0]->IsHidden());
	TestNull(TEXT("레이드 자유 이동 관전자 생성 안 함"), Players[0]->SpawnSpectatorPawn());
	TestEqual(TEXT("첫 진행 중 동료의 기존 Pawn 카메라 선택"), Players[0]->GetViewTarget(), static_cast<AActor*>(Bodies[1]));
	TestTrue(TEXT("관전 대상은 원래 플레이어가 계속 조작"), Bodies[1]->GetController() == Players[1]);
	TestTrue(TEXT("관전 중에는 입력 분기를 사용"), Players[0]->IsRaidSpectating());
	Players[0]->HandleAttackStarted();
	TestEqual(TEXT("좌클릭은 다음 관전 가능한 동료 선택"), Players[0]->GetViewTarget(), static_cast<AActor*>(Bodies[2]));
	Players[0]->HandleAimToggle();
	TestEqual(TEXT("우클릭은 이전 관전 가능한 동료 선택"), Players[0]->GetViewTarget(), static_cast<AActor*>(Bodies[1]));
	TestFalse(TEXT("본인 관전 거절"), Mode->CanSpectate_Implementation(Players[0], States[0]));
	TestFalse(TEXT("명단 밖 참가자 관전 거절"), Mode->CanSpectate_Implementation(Players[0], World->SpawnActor<APlayerState>()));
	Players[0]->AutoManageActiveCameraTarget(Bodies[0]);
	TestEqual(TEXT("늦은 자동 카메라가 동료 시점을 덮어쓰지 않음"), Players[0]->GetViewTarget(), static_cast<AActor*>(Bodies[1]));
	Mode->RefreshRaidSpectatingTargets();
	TestEqual(TEXT("반복 확인은 현재 대상 유지"), Players[0]->GetViewTarget(), static_cast<AActor*>(Bodies[1]));

	State->BeginExtraction(States[1], TEXT("Exit_Test"), 5.0f, 5.0);
	State->CompleteExtraction(States[1]);
	Mode->EnterSpectating(States[1], true);
	TestEqual(TEXT("대상이 탈출하면 남은 동료로 자동 전환"), Players[0]->GetViewTarget(), static_cast<AActor*>(Bodies[2]));
	TestEqual(TEXT("새 탈출자도 같은 진행 중 동료 관전"), Players[1]->GetViewTarget(), static_cast<AActor*>(Bodies[2]));

	FStructProperty* LifeProperty = FindFProperty<FStructProperty>(UPDHealthComponent::StaticClass(), TEXT("LifeState"));
	if (TestNotNull(TEXT("기존 생명 상태 시험 속성"), LifeProperty))
	{
		FPDLifeStateStruct& Life = *LifeProperty->ContainerPtrToValuePtr<FPDLifeStateStruct>(Bodies[2]->GetHealthComponent());
		Life.State = EPDLifeState::Dead;
		TestFalse(TEXT("개인 결과 복제 전에도 사망 대상 제외"), Mode->CanSpectate_Implementation(Players[0], States[2]));
		Mode->RefreshRaidSpectatingTargets();
		TestEqual(TEXT("유효 동료 없으면 고정 대기 시점"), Players[0]->GetViewTarget(), static_cast<AActor*>(Players[0]));
		Life.State = EPDLifeState::Alive;
		Mode->RefreshRaidSpectatingTargets();
		TestEqual(TEXT("일시적 대상 부재 후 재선택"), Players[0]->GetViewTarget(), static_cast<AActor*>(Bodies[2]));
	}
	State->MarkParticipantLeaving(States[2]);
	TestFalse(TEXT("나가기 승인된 대상 즉시 제외"), Mode->CanSpectate_Implementation(Players[0], States[2]));
	Mode->RefreshRaidSpectatingTargets();
	TestEqual(TEXT("이탈 후 기존 대상 참조 해제"), Players[0]->GetViewTarget(), static_cast<AActor*>(Players[0]));
	State->FailParticipant(States[2]);
	Mode->EnterSpectating(States[2], false);
	TestFalse(TEXT("사망 몸은 기존 정책대로 숨기지 않음"), Bodies[2]->IsHidden());
	TestTrue(TEXT("실패자도 동일 관전 상태"), Players[2]->IsInState(NAME_Spectating));
	/** 원격 클라이언트에서 Controller가 없는 동료 Pawn이 엔진 관전 회전을 읽는 경로를 재현합니다. */
	ATPSCharacterBase* RemoteBody = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(2000.0, 0.0, 0.0));
	if (TestNotNull(TEXT("원격 시점 시험 몸"), RemoteBody))
	{
		RemoteBody->SetRole(ROLE_SimulatedProxy);
		Players[0]->SetViewTarget(RemoteBody);
		const FRotator ExpectedView(18.0, 76.0, 0.0);
		Players[0]->BlendedTargetViewRotation = ExpectedView;
		TestTrue(TEXT("원격 Pawn은 엔진 관전 상하·좌우 회전을 읽음"), RemoteBody->GetViewRotation().Equals(ExpectedView));
		TestTrue(TEXT("기존 스프링암도 같은 회전을 사용"), RemoteBody->CameraBoom->GetTargetRotation().Equals(ExpectedView));
		RemoteBody->SetRole(ROLE_Authority);
	}
	Mode->ClearRaidSpectatorFlags();
	TestFalse(TEXT("귀환 전 관전자 전용 플래그 해제"), States[0]->IsOnlyASpectator());
	World->SetGameState(nullptr);
	Players[0]->ChangeState(NAME_Playing);
	Players[0]->AutoManageActiveCameraTarget(Bodies[0]);
	TestEqual(TEXT("레이드 밖 기존 자동 카메라 복귀"), Players[0]->GetViewTarget(), static_cast<AActor*>(Bodies[0]));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidSpectatingCameraTest, "PADO.Core.Raid.SpectatingCamera",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 이동 패킷으로 캡슐만 먼저 이동하는 상황과 호스트의 불연속 시점 회전을 재현합니다. */
bool FPDRaidSpectatingCameraTest::RunTest(const FString& Parameters)
{
    FWorldContext* Context = nullptr;
    UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
    if (!TestNotNull(TEXT("관전 카메라 시험 월드"), World))
    {
        return false;
    }
    World->SetGameState(World->SpawnActor<APDRaidGameState>());
    APDPlayerController* Viewer = World->SpawnActor<APDPlayerController>();
    APDPlayerController* TargetController = World->SpawnActor<APDPlayerController>();
    ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
    if (!Viewer || !TargetController || !Body)
    {
        AddError(TEXT("관전 카메라 시험 참가자 생성 실패"));
        PDTestWorldUtils::DestroyTestWorld(World);
        return false;
    }
    /** 호스트에는 로컬 관전자와 LocalPlayer가 없는 원격 참가자의 Controller가 함께 존재합니다. */
    Viewer->Player = NewObject<ULocalPlayer>(GEngine);
    TargetController->Possess(Body);
    Viewer->ChangeState(NAME_Spectating);
    Viewer->SetViewTarget(Body);
    Body->CameraBoom->bDoCollisionTest = false;
    Body->GetMesh()->SetRelativeLocation(Body->GetBaseTranslationOffset());
    const float FrameSeconds = 1.f / 60.f;
    const auto ReadCamera = [&]()
    {
        Body->CameraBoom->TickComponent(FrameSeconds, LEVELTICK_All, nullptr);
        FMinimalViewInfo Camera;
        Body->CalcCamera(FrameSeconds, Camera);
        return Camera;
    };
    const FMinimalViewInfo Initial = ReadCamera();
    TestFalse(TEXT("관전 대상은 호스트가 조작하는 몸이 아님"), Body->IsLocallyControlled());
    Body->SetActorLocation(FVector(100.f, 0.f, 0.f));
    const FVector BaseMeshPosition = Body->GetActorTransform().TransformPosition(Body->GetBaseTranslationOffset());
    Body->GetMesh()->SetWorldLocation(BaseMeshPosition - FVector(90.f, 0.f, 0.f));
    const FMinimalViewInfo FirstPacket = ReadCamera();
    TestTrue(TEXT("캡슐이 100 이동해도 카메라는 보간된 메시의 10 이동만 반영"),
        FirstPacket.Location.Equals(Initial.Location + FVector(10.f, 0.f, 0.f), .01f));
    Body->GetMesh()->SetWorldLocation(BaseMeshPosition - FVector(80.f, 0.f, 0.f));
    const FMinimalViewInfo NextFrame = ReadCamera();
    TestTrue(TEXT("다음 프레임도 메시 이동 보간을 그대로 따라감"),
        NextFrame.Location.Equals(Initial.Location + FVector(20.f, 0.f, 0.f), .01f));
    TestTrue(TEXT("카메라 보정은 서버 판정 캡슐 위치를 바꾸지 않음"),
        Body->GetActorLocation().Equals(FVector(100.f, 0.f, 0.f)));

    TargetController->SetControlRotation(FRotator(0.f, 90.f, 0.f));
    const FMinimalViewInfo Turning = ReadCamera();
    TestTrue(TEXT("호스트 관전은 수신된 90도 회전으로 즉시 튀지 않음"), Turning.Rotation.Yaw > 0.f && Turning.Rotation.Yaw < 90.f);
    const FVector SmoothedOrigin(20.f, 0.f, 0.f);
    const FVector ExpectedOrbit = SmoothedOrigin + Turning.Rotation.RotateVector(Initial.Location);
    TestTrue(TEXT("회전과 카메라 궤도 위치를 함께 보간"), Turning.Location.Equals(ExpectedOrbit, .01f));
    TestTrue(TEXT("관전은 대상의 실제 조준 방향을 바꾸지 않음"), TargetController->GetControlRotation().Equals(FRotator(0.f, 90.f, 0.f)));

    APDPlayerController* RemoteViewer = World->SpawnActor<APDPlayerController>();
    RemoteViewer->ChangeState(NAME_Spectating);
    RemoteViewer->SetViewTarget(Body);
    const FMinimalViewInfo SharedTarget = ReadCamera();
    TestTrue(TEXT("다른 원격 관전자의 대상 선택이 호스트 보간을 초기화하지 않음"),
        SharedTarget.Rotation.Yaw > Turning.Rotation.Yaw && SharedTarget.Rotation.Yaw < 90.f);
    RemoteViewer->SetViewTarget(RemoteViewer);

    Viewer->SetViewTarget(Viewer);
    Viewer->SetViewTarget(Body);
    const FMinimalViewInfo Reselected = ReadCamera();
    TestTrue(TEXT("대상 재선택은 이전 보간 회전을 재사용하지 않음"), Reselected.Rotation.Equals(FRotator(0.f, 90.f, 0.f)));
    Body->SetRole(ROLE_SimulatedProxy);
    TargetController->SetControlRotation(FRotator(0.f, 45.f, 0.f));
    const FMinimalViewInfo ClientView = ReadCamera();
    TestTrue(TEXT("원격 클라이언트는 엔진의 관전 회전을 추가 지연 없이 사용"), ClientView.Rotation.Equals(FRotator(0.f, 45.f, 0.f)));
    Body->SetRole(ROLE_Authority);

    /** 보정된 카메라 경로에 벽이 있으면 메시를 따라 이동한 뒤에도 벽 앞에 머물러야 합니다. */
    AActor* Wall = World->SpawnActor<AActor>();
    UBoxComponent* Blocker = NewObject<UBoxComponent>(Wall);
    Wall->SetRootComponent(Blocker);
    Blocker->SetBoxExtent(FVector(10.f, 500.f, 500.f));
    Blocker->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Blocker->SetCollisionResponseToAllChannels(ECR_Ignore);
    Blocker->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
    Blocker->RegisterComponent();
    Wall->SetActorLocation(FVector(-130.f, 0.f, 0.f));
    Body->CameraBoom->bDoCollisionTest = true;
    TargetController->SetControlRotation(FRotator::ZeroRotator);
    Viewer->SetViewTarget(Viewer);
    Viewer->SetViewTarget(Body);
    const FMinimalViewInfo AtWall = ReadCamera();
    TestTrue(TEXT("보간으로 이동한 관전 카메라도 벽을 통과하지 않음"), AtWall.Location.X > -120.f);
    Blocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    Viewer->SetViewTarget(Viewer);
    TargetController->Player = NewObject<ULocalPlayer>(GEngine);
    TargetController->ChangeState(NAME_Playing);
    TargetController->SetViewTarget(Body);
    const FMinimalViewInfo Playing = ReadCamera();
    TestTrue(TEXT("일반 플레이어는 기존 카메라 위치 유지"), Playing.Location.Equals(Body->FollowCamera->GetComponentLocation(), .01f));
    TestTrue(TEXT("일반 플레이어는 기존 시점 회전 유지"), Playing.Rotation.Equals(Body->FollowCamera->GetComponentRotation()));
    PDTestWorldUtils::DestroyTestWorld(World);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidSpectatingCrouchTest, "PADO.Core.Raid.SpectatingCrouch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 실제 CMC의 앉기·일어서기를 사용해 직접 조작과 관전의 높이 보간 및 수직 이동 보존을 검증합니다. */
bool FPDRaidSpectatingCrouchTest::RunTest(const FString& Parameters)
{
    FWorldContext* Context = nullptr;
    UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
    if (!TestNotNull(TEXT("앉기 관전 시험 월드"), World))
    {
        return false;
    }
    World->SetGameState(World->SpawnActor<APDRaidGameState>());
    APDPlayerController* Viewer = World->SpawnActor<APDPlayerController>();
    APDPlayerController* RemoteController = World->SpawnActor<APDPlayerController>();
    APDPlayerController* LocalController = World->SpawnActor<APDPlayerController>();
    ATPSCharacterBase* RemoteBody = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0.f, 0.f, 500.f));
    ATPSCharacterBase* LocalBody = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(2000.f, 0.f, 500.f));
    if (!Viewer || !RemoteController || !LocalController || !RemoteBody || !LocalBody)
    {
        AddError(TEXT("앉기 관전 시험 참가자 생성 실패"));
        PDTestWorldUtils::DestroyTestWorld(World);
        return false;
    }
    Viewer->Player = NewObject<ULocalPlayer>(GEngine);
    LocalController->Player = NewObject<ULocalPlayer>(GEngine);
    RemoteController->Possess(RemoteBody);
    LocalController->Possess(LocalBody);
    Viewer->ChangeState(NAME_Spectating);
    Viewer->SetViewTarget(RemoteBody);
    LocalController->SetViewTarget(LocalBody);
    for (ATPSCharacterBase* Body : {RemoteBody, LocalBody})
    {
        Body->CameraBoom->bDoCollisionTest = false;
        Body->GetTPSMovement()->SetMovementMode(MOVE_Walking);
    }
    const float FrameSeconds = 1.f / 60.f;
    const auto ReadCamera = [&](ATPSCharacterBase* Body)
    {
        Body->GetMesh()->UpdateComponentToWorld();
        Body->CameraBoom->TickComponent(FrameSeconds, LEVELTICK_All, nullptr);
        FMinimalViewInfo Camera;
        Body->CalcCamera(FrameSeconds, Camera);
        return Camera;
    };
    const FMinimalViewInfo Standing = ReadCamera(RemoteBody);
    ReadCamera(LocalBody);
    RemoteBody->GetTPSMovement()->Crouch();
    LocalBody->GetTPSMovement()->Crouch();
    TestTrue(TEXT("원격 몸도 실제 앉기 판정 완료"), RemoteBody->bIsCrouched);
    LocalBody->Tick(FrameSeconds);
    const FMinimalViewInfo Crouching = ReadCamera(RemoteBody);
    const FMinimalViewInfo LocalCrouching = ReadCamera(LocalBody);
    TestTrue(TEXT("관전도 직접 조작 플레이어와 같은 첫 프레임 앉기 높이"),
        FMath::IsNearlyEqual(Crouching.Location.Z, LocalCrouching.Location.Z, .01));
    TestTrue(TEXT("앉기 높이가 즉시 최종 위치로 튀지 않음"),
        Crouching.Location.Z > RemoteBody->FollowCamera->GetComponentLocation().Z + .01);

    /** 보간 도중 즉시 일어나도 기존 잔여 높이에서 자연스럽게 방향을 바꿉니다. */
    RemoteBody->GetTPSMovement()->UnCrouch();
    LocalBody->GetTPSMovement()->UnCrouch();
    LocalBody->Tick(FrameSeconds);
    const FMinimalViewInfo Reversed = ReadCamera(RemoteBody);
    const FMinimalViewInfo LocalReversed = ReadCamera(LocalBody);
    TestTrue(TEXT("빠른 앉기 취소도 직접 조작과 같은 높이로 이어짐"),
        FMath::IsNearlyEqual(Reversed.Location.Z, LocalReversed.Location.Z, .01));
    TestTrue(TEXT("일어서기도 즉시 최종 높이로 튀지 않음"), Reversed.Location.Z < Standing.Location.Z - .01);

    RemoteBody->GetTPSMovement()->Crouch();
    const FMinimalViewInfo BeforeJump = ReadCamera(RemoteBody);
    RemoteBody->SetActorLocation(RemoteBody->GetActorLocation() + FVector(0.f, 0.f, 100.f));
    /** 높이 보간의 경과 시간 없이 실제 월드 수직 이동만 주어 점프를 지연시키지 않는지 확인합니다. */
    RemoteBody->CameraBoom->TickComponent(0.f, LEVELTICK_All, nullptr);
    FMinimalViewInfo AfterJump;
    RemoteBody->CalcCamera(0.f, AfterJump);
    TestTrue(TEXT("앉기 보간 중에도 실제 수직 이동 100을 그대로 반영"),
        FMath::IsNearlyEqual(AfterJump.Location.Z - BeforeJump.Location.Z, 100.0, .01));

    /** 이미 앉은 다른 동료를 처음 선택할 때는 이전 대상의 높이에서 보간하지 않습니다. */
    Viewer->SetViewTarget(Viewer);
    Viewer->SetViewTarget(RemoteBody);
    const FMinimalViewInfo Reselected = ReadCamera(RemoteBody);
    TestTrue(TEXT("앉은 대상 재선택은 해당 대상의 현재 높이로 초기화"),
        Reselected.Location.Equals(RemoteBody->FollowCamera->GetComponentLocation(), .01));

    /** 클라이언트의 복제 앉기처럼 캡슐 위치와 크기가 갱신되고 Controller가 없는 상태도 확인합니다. */
    RemoteController->UnPossess();
    RemoteBody->SetRole(ROLE_SimulatedProxy);
    const float CrouchedHalfHeight = RemoteBody->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const float StandingHalfHeight = RemoteBody->GetClass()->GetDefaultObject<ATPSCharacterBase>()
        ->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const float HeightChange = StandingHalfHeight - CrouchedHalfHeight;
    RemoteBody->SetActorLocation(RemoteBody->GetActorLocation() + FVector(0.f, 0.f, HeightChange));
    RemoteBody->GetTPSMovement()->UnCrouch(true);
    const FMinimalViewInfo ClientStanding = ReadCamera(RemoteBody);
    TestTrue(TEXT("클라이언트의 복제 일어서기도 최종 높이까지 보간"),
        ClientStanding.Location.Z < RemoteBody->FollowCamera->GetComponentLocation().Z - .01);
    /** 캡슐만 먼저 100 올라가고 메시는 아직 제자리에 있는 네트워크 이동도 추가 지연 없이 보존합니다. */
    RemoteBody->SetActorLocation(RemoteBody->GetActorLocation() + FVector(0.f, 0.f, 100.f));
    const FVector MeshBase = RemoteBody->GetActorTransform().TransformPosition(RemoteBody->GetBaseTranslationOffset());
    RemoteBody->GetMesh()->SetWorldLocation(MeshBase - FVector(0.f, 0.f, 100.f));
    RemoteBody->CameraBoom->TickComponent(0.f, LEVELTICK_All, nullptr);
    FMinimalViewInfo NetworkStep;
    RemoteBody->CalcCamera(0.f, NetworkStep);
    TestTrue(TEXT("앉기 보간 중에도 CMC가 상쇄한 수직 패킷 이동은 화면에 튀지 않음"),
        FMath::IsNearlyEqual(NetworkStep.Location.Z, ClientStanding.Location.Z, .01));
    RemoteBody->GetMesh()->SetWorldLocation(MeshBase);
    for (int32 Frame = 0; Frame < 120; ++Frame)
    {
        ReadCamera(RemoteBody);
    }
    const FMinimalViewInfo Settled = ReadCamera(RemoteBody);
    TestTrue(TEXT("보간 완료 후 원래 카메라 높이에 정확히 수렴"),
        Settled.Location.Equals(RemoteBody->FollowCamera->GetComponentLocation(), .01));
    RemoteBody->SetRole(ROLE_Authority);
    PDTestWorldUtils::DestroyTestWorld(World);
    return true;
}

#endif
