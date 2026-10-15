#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Character/PDPlayerController.h"
#include "Character/PDHealthComponent.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Camera/PlayerCameraManager.h"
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
	State->PlayerArray.Append(States);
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

#endif
