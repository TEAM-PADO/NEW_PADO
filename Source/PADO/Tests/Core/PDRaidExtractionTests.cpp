#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDTestWorldUtils.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/Struct/PDPersonalItemSnapshot.h"
#include "Character/PDHealthComponent.h"
#include "Character/PDPlayerController.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tracks/MovieSceneLevelVisibilityTrack.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidExtractionStateTest, "PADO.Core.Raid.ExtractionState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 참가자 등록과 탈출 상태 전이가 중복·늦은 요청에 안전한지 검증합니다. */
bool FPDRaidExtractionStateTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("시험 월드"), World))
	{
		return false;
	}

	APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
	APlayerState* First = World->SpawnActor<APlayerState>();
	APlayerState* Second = World->SpawnActor<APlayerState>();
	if (TestNotNull(TEXT("레이드 상태"), State) && TestNotNull(TEXT("첫 참가자"), First)
		&& TestNotNull(TEXT("두 번째 참가자"), Second))
	{
		TArray<APlayerState*> Players = {First, Second, First, nullptr};
		State->InitializeRaidParticipants(Players);
		TestEqual(TEXT("유효한 참가자를 중복 없이 등록"), State->GetRaidParticipants().Num(), 2);
		TestEqual(TEXT("최초 상태는 활동 중"), State->FindRaidParticipant(First)->State, EPDRaidParticipantState::Active);

		TestFalse(TEXT("식별자 없는 탈출구 거절"), State->BeginExtraction(First, NAME_None, 5.0f, 10.0));
		TestFalse(TEXT("올바르지 않은 체류 시간 거절"), State->BeginExtraction(First, TEXT("Exit_A"), 0.0f, 10.0));
		TestTrue(TEXT("탈출 대기 시작"), State->BeginExtraction(First, TEXT("Exit_A"), 5.0f, 10.0));
		TestEqual(TEXT("탈출구 전체 체류 시간 보관"), State->FindRaidParticipant(First)->ExtractionDurationSeconds, 5.0f);
		TestEqual(TEXT("서버 종료 시각 보관"), State->FindRaidParticipant(First)->ExtractionEndServerTime, 10.0);
		TestFalse(TEXT("대기 중 다른 탈출구 중복 진입 거절"), State->BeginExtraction(First, TEXT("Exit_B"), 5.0f, 11.0));
		TestFalse(TEXT("다른 탈출구 이탈은 기존 대기를 취소하지 않음"), State->CancelExtraction(First, TEXT("Exit_B")));
		TestTrue(TEXT("같은 탈출구 이탈은 대기를 취소"), State->CancelExtraction(First, TEXT("Exit_A")));
		TestEqual(TEXT("이탈 후 활동 상태 복구"), State->FindRaidParticipant(First)->State, EPDRaidParticipantState::Active);

		TestTrue(TEXT("재진입 가능"), State->BeginExtraction(First, TEXT("Exit_A"), 5.0f, 20.0));
		TestTrue(TEXT("정상 탈출은 한 번만 확정"), State->CompleteExtraction(First));
		TestFalse(TEXT("완료 후 중복 완료 거절"), State->CompleteExtraction(First));
		TestFalse(TEXT("완료한 참가자의 실패 덮어쓰기 거절"), State->FailParticipant(First));

		TestTrue(TEXT("활동 중 참가자의 실패 확정"), State->FailParticipant(Second));
		TestFalse(TEXT("실패한 참가자는 탈출 대기 불가"), State->BeginExtraction(Second, TEXT("Exit_A"), 5.0f, 30.0));
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidExtractionRulesTest, "PADO.Core.Raid.ExtractionRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 탈출구 완료 요청이 현재 체류와 일치하고 생존한 경우에만 승인되는지 검증합니다. */
bool FPDRaidExtractionRulesTest::RunTest(const FString& Parameters)
{
	FPDRaidParticipant Participant;
	Participant.State = EPDRaidParticipantState::Extracting;
	Participant.ExtractionId = TEXT("Exit_A");
	Participant.ExtractionDurationSeconds = 5.0f;
	Participant.ExtractionEndServerTime = 10.0;

	TestTrue(TEXT("같은 탈출구 체류 완료와 생존 상태면 승인"),
		APDRaidGameMode::CanApplyStayCompletion(Participant, TEXT("Exit_A"), false));
	TestFalse(TEXT("다른 탈출구의 늦은 완료 요청은 거절"),
		APDRaidGameMode::CanApplyStayCompletion(Participant, TEXT("Exit_B"), false));
	TestFalse(TEXT("체류 완료와 사망이 겹치면 사망 우선"),
		APDRaidGameMode::CanApplyStayCompletion(Participant, TEXT("Exit_A"), true));
	Participant.State = EPDRaidParticipantState::Failed;
	TestFalse(TEXT("이미 실패한 결과는 완료로 바꾸지 않음"),
		APDRaidGameMode::CanApplyStayCompletion(Participant, TEXT("Exit_A"), false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidResultRulesTest, "PADO.Core.Raid.ResultRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 전원 결과 확정 조건과 미탈출 물품 손실 범위를 검증합니다. */
bool FPDRaidResultRulesTest::RunTest(const FString& Parameters)
{
	FPDRaidParticipant First;
	First.State = EPDRaidParticipantState::Extracted;
	FPDRaidParticipant Second;
	Second.State = EPDRaidParticipantState::Failed;
	TArray<FPDRaidParticipant> Participants = {First, Second};
	TestFalse(TEXT("탈출·실패만 남으면 전체 결과 확정 가능"),
		APDRaidGameMode::HasUnresolvedParticipant(Participants));

	Participants[1].State = EPDRaidParticipantState::Active;
	TestTrue(TEXT("활동 참가자가 남으면 레이드 유지"),
		APDRaidGameMode::HasUnresolvedParticipant(Participants));
	Participants[1].State = EPDRaidParticipantState::Extracting;
	TestTrue(TEXT("탈출 대기 참가자가 남아도 레이드 유지"),
		APDRaidGameMode::HasUnresolvedParticipant(Participants));

	FPDPersonalItemSnapshot Current;
	Current.Inventory.SetNum(1);
	Current.Equipment.SetNum(1);
	Current.Quickslots.SetNum(4);
	Current.Stash.SetNum(1);
	const FPDPersonalItemSnapshot Failed = UPDProfileSubsystem::MakeFailedRaidSnapshot(Current);
	TestTrue(TEXT("미탈출 실패 시 인벤토리 제거"), Failed.Inventory.IsEmpty());
	TestTrue(TEXT("미탈출 실패 시 장비 제거"), Failed.Equipment.IsEmpty());
	TestTrue(TEXT("미탈출 실패 시 퀵슬롯 등록 제거"), Failed.Quickslots.IsEmpty());
	TestEqual(TEXT("개인 창고 데이터는 유지"), Failed.Stash.Num(), 1);
	TestEqual(TEXT("스냅샷 버전은 유지"), Failed.Version, Current.Version);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidWipeRulesTest, "PADO.Core.Raid.WipeRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 기존 생명 컴포넌트로 전원 기절·혼합 결과·미초기화 참가자의 전멸 판정을 검증합니다. */
bool FPDRaidWipeRulesTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(Context);
	if (!TestNotNull(TEXT("전멸 시험 월드"), World))
	{
		return false;
	}
	ATPSCharacterBase* First = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	ATPSCharacterBase* Second = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	FStructProperty* LifeProperty = FindFProperty<FStructProperty>(UPDHealthComponent::StaticClass(), TEXT("LifeState"));
	if (!TestNotNull(TEXT("첫 참가자"), First) || !TestNotNull(TEXT("두 번째 참가자"), Second)
		|| !TestNotNull(TEXT("생명 상태 속성"), LifeProperty))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	/** 전투 구현을 수정하지 않고 시험 사본의 생명 상태만 설정합니다. */
	FPDLifeStateStruct& FirstLife = *LifeProperty->ContainerPtrToValuePtr<FPDLifeStateStruct>(First->GetHealthComponent());
	FPDLifeStateStruct& SecondLife = *LifeProperty->ContainerPtrToValuePtr<FPDLifeStateStruct>(Second->GetHealthComponent());
	FPDRaidParticipant Host;
	Host.PlayerState = First->GetPlayerState();
	FPDRaidParticipant Guest;
	Guest.PlayerState = Second->GetPlayerState();
	TArray<FPDRaidParticipant> Participants = {Host, Guest};
	TestFalse(TEXT("활동 가능한 두 사람은 전멸 아님"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	FirstLife.State = EPDLifeState::Downed;
	TestFalse(TEXT("한 명이라도 생존 활동 가능하면 기절자의 레이드 유지"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	Participants[0].State = EPDRaidParticipantState::Extracting;
	SecondLife.State = EPDLifeState::Downed;
	TestTrue(TEXT("탈출 대기 포함 전원 기절이면 전멸"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	SecondLife.State = EPDLifeState::Dead;
	TestTrue(TEXT("기절·사망 혼합도 전멸"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	Participants[1].State = EPDRaidParticipantState::Extracted;
	SecondLife.State = EPDLifeState::Alive;
	TestTrue(TEXT("이미 탈출한 생존자는 남은 기절자를 소생할 수 없음"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	Participants[1].State = EPDRaidParticipantState::Failed;
	TestTrue(TEXT("실패 완료자는 전멸 대상에서 제외"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	Participants[0].State = EPDRaidParticipantState::Extracted;
	TestFalse(TEXT("남은 미탈출 인원이 없으면 전멸 대신 기존 전체 결과 처리"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	Participants[0].State = EPDRaidParticipantState::Active;
	Participants[0].PlayerState = World->SpawnActor<APlayerState>();
	TestFalse(TEXT("Pawn 없는 미초기화 참가자를 전멸로 오인하지 않음"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	Participants.SetNum(1);
	Participants[0] = Host;
	TestTrue(TEXT("1인 기절도 소생 가능한 동료가 없어 전멸"), APDRaidGameMode::IsRemainingPartyWiped(Participants));
	TestFalse(TEXT("빈 명단은 전멸 아님"), APDRaidGameMode::IsRemainingPartyWiped({}));
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidExtractionCinematicTest, "PADO.Core.Raid.ExtractionCinematic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidExtractionCinematicTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Cinematic test world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	World->SetGameState(World->SpawnActor<APDRaidGameState>());
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	if (!TestNotNull(TEXT("Cinematic viewer"), Controller)) return false;
	Controller->Player = NewObject<ULocalPlayer>(GEngine);
	Controller->ChangeState(NAME_Spectating);
	Controller->ClientNotifyRaidResult(true, true, false);
	TestFalse(TEXT("An ordinary extraction does not start the cinematic"), Controller->IsPlayingRaidExtractionCinematic());
	Controller->ClientNotifyRaidResult(true, true, true);
	if (!TestTrue(TEXT("An eligible extraction starts the cinematic"), Controller->IsPlayingRaidExtractionCinematic())) return false;

	TActorIterator<ALevelSequenceActor> SequenceActors(World);
	ALevelSequenceActor* SequenceActor = SequenceActors ? *SequenceActors : nullptr;
	if (!TestNotNull(TEXT("Local cinematic actor"), SequenceActor)) return false;
	const UMovieScene& Scene = *SequenceActor->GetSequence()->GetMovieScene();
	TestFalse(TEXT("The cinematic cannot hide the raid sublevel"), Scene.GetTracks().ContainsByPredicate(
		[](const UMovieSceneTrack* Track) { return Track->IsA<UMovieSceneLevelVisibilityTrack>(); }));
	TestFalse(TEXT("The cinematic cannot disable the cave gate collision"), Scene.GetBindings().ContainsByPredicate(
		[](const FMovieSceneBinding& Binding)
		{
			return Binding.GetTracks().ContainsByPredicate([](const UMovieSceneTrack* Track)
			{
				const UMovieScenePropertyTrack* Property = Cast<UMovieScenePropertyTrack>(Track);
				return Property && Property->GetPropertyName() == TEXT("bActorEnableCollision");
			});
		}));

	AActor* SpectatorTarget = World->SpawnActor<AActor>();
	Controller->ClientSetViewTarget(SpectatorTarget);
	TestTrue(TEXT("Spectator updates wait until the cinematic ends"), Controller->GetViewTarget() != SpectatorTarget);
	SequenceActor->GetSequencePlayer()->OnFinished.Broadcast();
	TestFalse(TEXT("Sequence completion clears playback"), Controller->IsPlayingRaidExtractionCinematic());
	TestEqual(TEXT("The latest spectator target takes effect after playback"), Controller->GetViewTarget(), SpectatorTarget);
	return true;
}

#endif
