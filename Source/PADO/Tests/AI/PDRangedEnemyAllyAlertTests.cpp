#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "Character/PDHealthComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyAllyAlertTest, "PADO.AI.RangedEnemy.AllyAlert",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PDRangedEnemyAllyAlertTests
{
	struct FUnit
	{
		APDRangedEnemy* Enemy = nullptr;
		APDRangedEnemyController* AI = nullptr;
	};

	void Face(const FUnit& Unit, const float Yaw)
	{
		Unit.Enemy->SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
		Unit.AI->SetControlRotation(FRotator(0.0f, Yaw, 0.0f));
	}
}

/**
 * 직접 발견 알림의 발신·수신 규칙을 직접 호출로 검증한다.
 * 시야: 실제 수집 경로(CollectVisibleTargets)의 거리·시야각·선 검사를 쓰고, 시야 설정은 BP 대신 시험에서 넣는다.
 * 대역: StateTree(Combat 진입=BeginCombatFocus, 순찰 복귀=EndEngagement, 단서 소비=ClearLastSeenInvestigation)는 직접 호출한다.
 * 범위 밖: 실제 Perception 갱신 주기, NavMesh 이동·도착, StateTree LastSeen 전환과 수색 시간은 PIE에서 확인해야 한다.
 */
bool FPDRangedEnemyAllyAlertTest::RunTest(const FString& Parameters)
{
	using namespace PDRangedEnemyAllyAlertTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Ally alert world"), World)) return false;
	World->CreateAISystem();
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// 원거리 적을 놓고 빙의한 뒤 시야 설정을 넣는다. 시선 방향은 컨트롤 회전으로도 맞춘다(시야 판정이 이 값을 읽는다).
	// 보호 멤버(Perception)를 쓰므로 friend인 이 함수 안의 람다로 둔다.
	auto SpawnUnit = [World, &Spawn](const FVector& Location, const float Yaw)
	{
		FUnit Unit;
		const FRotator Rotation(0.0f, Yaw, 0.0f);
		Unit.Enemy = World->SpawnActor<APDRangedEnemy>(Location, Rotation, Spawn);
		Unit.AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
		if (!Unit.Enemy || !Unit.AI) return FUnit();
		Unit.AI->Possess(Unit.Enemy);
		Unit.AI->SetControlRotation(Rotation);
		UAISenseConfig_Sight* Sight = NewObject<UAISenseConfig_Sight>(Unit.AI->Perception);
		Sight->SightRadius = 3000.0f;
		Sight->LoseSightRadius = 3500.0f;
		Sight->PeripheralVisionAngleDegrees = 60.0f;
		Sight->DetectionByAffiliation.bDetectEnemies = true;
		Sight->DetectionByAffiliation.bDetectNeutrals = true;
		Sight->DetectionByAffiliation.bDetectFriendlies = true;
		Unit.AI->Perception->ConfigureSense(*Sight);
		return Unit;
	};

	ATPSCharacterBase* Player = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1200, 0, 100));
	APlayerController* PlayerController = World->SpawnActor<APlayerController>(Spawn);
	// 발견자는 +X를 본다. 기본 반경 1500cm.
	const FUnit Sender = SpawnUnit(FVector(0, 0, 100), 0.0f);
	// 반경 안, 표적을 등진 수신자.
	const FUnit Blind = SpawnUnit(FVector(-500, 0, 100), 180.0f);
	// 반경 안, 표적이 시야각 안에 있는 수신자.
	const FUnit Seeing = SpawnUnit(FVector(0, 800, 100), 0.0f);
	// 발견자 반경 밖(2000cm). 지원자(Seeing)로부터는 1200cm라 재전파 감시에 쓴다.
	const FUnit Witness = SpawnUnit(FVector(0, 2000, 100), 90.0f);
	// 반경 안이지만 이미 소리 단서·피격 대응이 있는 수신자.
	const FUnit Noisy = SpawnUnit(FVector(-700, 0, 100), 180.0f);
	const FUnit Hit = SpawnUnit(FVector(-700, 300, 100), 180.0f);
	// 반경 안의 사망한 원거리 적.
	const FUnit Dead = SpawnUnit(FVector(-300, -300, 100), 180.0f);
	// 반경 안이지만 컨트롤러가 없는 원거리 적, 원거리 적이 아닌 AI.
	APDRangedEnemy* Unpossessed = World->SpawnActor<APDRangedEnemy>(FVector(0, -500, 100), FRotator(0, 180, 0), Spawn);
	ACharacter* OtherKind = World->SpawnActor<ACharacter>(FVector(300, -300, 100), FRotator(0, 180, 0), Spawn);
	APDRangedEnemyController* OtherKindAI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	if (!Player || !PlayerController || !Sender.AI || !Blind.AI || !Seeing.AI || !Witness.AI || !Noisy.AI || !Hit.AI
		|| !Dead.AI || !Unpossessed || !OtherKind || !OtherKindAI)
	{
		AddError(TEXT("Ally alert actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	PlayerController->Possess(Player);
	OtherKindAI->Possess(OtherKind);
	Noisy.AI->TargetSensing->RememberNoise(FVector(-1500, 0, 100));
	Hit.AI->bHasHitDirectionToInvestigate = true;
	Dead.Enemy->GetHealthComponent()->Kill(nullptr, nullptr);
	TestFalse(TEXT("The dead receiver is dead"), Dead.Enemy->IsAlive());

	// 발견: 시야 안의 플레이어를 기존 규칙으로 표적으로 고른다. 이 시점에는 아직 알리지 않는다.
	Sender.AI->SelectVisibleTarget();
	if (!TestTrue(TEXT("The sender sees the player directly"), Sender.AI->GetCurrentTarget() == Player))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	TestFalse(TEXT("Target selection alone does not alert"), Blind.AI->IsInvestigatingAllyAlert());
	const FVector SeenLocation = Sender.AI->TargetSensing->GetLastSeenLocation();
	TestTrue(TEXT("The alert location uses the observed actor location"), SeenLocation.Equals(FVector(1200, 0, 100), 1.0f));

	int32 BlindDecisions = 0;
	Blind.AI->OnDecisionChanged.AddLambda([&BlindDecisions]() { ++BlindDecisions; });

	// 새 교전 시작(Combat 진입) → 한 번 알린다.
	Sender.AI->BeginCombatFocus();
	TestTrue(TEXT("Combat entry starts an engagement"), Sender.Enemy->IsEngagementActive());
	TestTrue(TEXT("The sender records the alert"), Sender.Enemy->HasSentAllyAlert());
	TestTrue(TEXT("The sender keeps its own warning shot"), Sender.Enemy->ShouldFireWarningShot());
	TestFalse(TEXT("The sender does not receive its own alert"), Sender.AI->IsInvestigatingAllyAlert());

	// 보이지 않는 수신자: 전달 당시 위치만 조사하고, 직접 관측 기록은 만들지 않는다.
	TestTrue(TEXT("Blind receiver investigates the alert"), Blind.AI->IsInvestigatingAllyAlert());
	TestTrue(TEXT("The alert feeds the last-seen investigation path"), Blind.AI->HasLastSeenLocationToInvestigate());
	TestTrue(TEXT("Blind receiver goes to the sender's observed location"), Blind.AI->GetLastSeenLocation().Equals(SeenLocation, 1.0f));
	TestTrue(TEXT("The alert keeps the player only as identity"), Blind.AI->GetAllyAlertTarget() == Player);
	TestFalse(TEXT("Blind receiver has no visible target"), Blind.AI->HasVisibleTarget());
	TestFalse(TEXT("The alert does not create a direct last-seen record"), Blind.AI->TargetSensing->HasLastSeenLocation());
	TestFalse(TEXT("The alert does not create a noise clue"), Blind.AI->TargetSensing->HasNoise());
	TestEqual(TEXT("Blind receiver notifies the decision once"), BlindDecisions, 1);
	TestTrue(TEXT("Blind receiver is a supporter for this engagement"), Blind.Enemy->HasJoinedByAllyAlert());

	// 보이는 수신자: 기존 표적 선정 규칙으로 교전하고 알림 위치는 쓰지 않는다.
	TestTrue(TEXT("Seeing receiver selects the player through sight"), Seeing.AI->GetCurrentTarget() == Player);
	TestFalse(TEXT("Seeing receiver does not investigate the alert"), Seeing.AI->IsInvestigatingAllyAlert());
	TestTrue(TEXT("Seeing receiver is a supporter for this engagement"), Seeing.Enemy->HasJoinedByAllyAlert());

	// 제외 대상.
	TestFalse(TEXT("A receiver outside the radius is not alerted"), Witness.AI->HasLastSeenLocationToInvestigate());
	TestFalse(TEXT("A dead receiver is not alerted"), Dead.AI->IsInvestigatingAllyAlert());
	TestFalse(TEXT("Another AI kind is not alerted"), OtherKindAI->HasLastSeenLocationToInvestigate());
	TestFalse(TEXT("An unpossessed ranged enemy is not marked"), Unpossessed->HasJoinedByAllyAlert());
	// 우선 대응을 덮어쓰지 않는다.
	TestFalse(TEXT("A noise clue is not overwritten"), Noisy.AI->IsInvestigatingAllyAlert());
	TestTrue(TEXT("The noise clue remains"), Noisy.AI->TargetSensing->HasNoise());
	TestFalse(TEXT("A hit response is not overwritten"), Hit.AI->IsInvestigatingAllyAlert());
	TestTrue(TEXT("The hit response remains"), Hit.AI->HasHitDirectionToInvestigate());

	// 숨은 위치 추적 없음: 플레이어가 움직여도 보이지 않는 수신자의 조사 위치는 그대로다.
	Player->SetActorLocation(FVector(1500, 300, 100));
	Blind.AI->SelectVisibleTarget();
	TestFalse(TEXT("Blind receiver still cannot see the player"), Blind.AI->HasVisibleTarget());
	TestTrue(TEXT("The alert location stays fixed"), Blind.AI->GetLastSeenLocation().Equals(SeenLocation, 1.0f));

	// 반복 알림: 이미 지원 대응 중이면 무시하고 결정 갱신(이동·수색 재시작)을 일으키지 않는다.
	TestFalse(TEXT("A repeated alert is ignored"), Blind.AI->ReceiveAllyAlert(*Seeing.Enemy, *Player, FVector(9000, 0, 100)));
	TestTrue(TEXT("A repeated alert does not move the goal"), Blind.AI->GetLastSeenLocation().Equals(SeenLocation, 1.0f));
	TestEqual(TEXT("A repeated alert does not notify the decision"), BlindDecisions, 1);
	// 이미 Combat 중인 적은 알림으로 표적을 바꾸지 않는다.
	TestFalse(TEXT("A combat enemy ignores alerts"), Seeing.AI->ReceiveAllyAlert(*Sender.Enemy, *Player, FVector(9000, 0, 100)));
	TestTrue(TEXT("The combat target is unchanged"), Seeing.AI->GetCurrentTarget() == Player);

	// 지원자는 Combat에 들어가도 다시 알리지 않는다. 경고사격은 자기 교전에서 한 번 허용된다.
	Seeing.AI->BeginCombatFocus();
	TestFalse(TEXT("A supporter does not re-broadcast"), Seeing.Enemy->HasSentAllyAlert());
	TestFalse(TEXT("No chained alert reaches the witness"), Witness.AI->HasLastSeenLocationToInvestigate());
	TestTrue(TEXT("A supporter keeps its own opening warning"), Seeing.Enemy->ShouldFireWarningShot());

	// 조사 중인 지원자가 직접 발견하면 관측 기반 교전으로 바뀌고, 역시 재전파하지 않는다.
	Face(Blind, 0.0f);
	Blind.AI->SelectVisibleTarget();
	TestTrue(TEXT("A supporter that sees the player engages it"), Blind.AI->GetCurrentTarget() == Player);
	TestFalse(TEXT("Direct sight replaces the alert location"), Blind.AI->IsInvestigatingAllyAlert());
	Blind.AI->BeginCombatFocus();
	TestFalse(TEXT("A supporter's own rediscovery does not re-broadcast"), Blind.Enemy->HasSentAllyAlert());

	// 같은 교전의 재진입(표적 교체·수색 후 재발견)에서는 다시 알리지 않는다.
	const FUnit Later = SpawnUnit(FVector(-500, 500, 100), 180.0f);
	if (!Later.AI)
	{
		AddError(TEXT("Late receiver could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Sender.AI->EndCombatFocus();
	Sender.AI->BeginCombatFocus();
	TestFalse(TEXT("Re-entering Combat in the same engagement does not alert"), Later.AI->IsInvestigatingAllyAlert());

	// 순찰 복귀로 교전이 끝난 뒤의 직접 발견은 새 교전이므로 다시 알린다.
	Sender.AI->EndCombatFocus();
	Sender.Enemy->EndEngagement();
	TestFalse(TEXT("Patrol clears the alert record"), Sender.Enemy->HasSentAllyAlert());
	Sender.AI->SelectVisibleTarget();
	const FVector SecondSeenLocation = Sender.AI->TargetSensing->GetLastSeenLocation();
	Sender.AI->BeginCombatFocus();
	TestTrue(TEXT("A new engagement after patrol alerts again"), Later.AI->IsInvestigatingAllyAlert());
	TestTrue(TEXT("The new alert carries the new observed location"), Later.AI->GetLastSeenLocation().Equals(SecondSeenLocation, 1.0f));
	TestTrue(TEXT("A new engagement permits a new warning"), Sender.Enemy->ShouldFireWarningShot());

	// 단서 소비: 알림 위치를 지우되, 같은 교전의 추가 알림은 계속 무시한다.
	Later.AI->ClearLastSeenInvestigation();
	TestFalse(TEXT("Clearing the last-seen clue clears the alert"), Later.AI->HasLastSeenLocationToInvestigate());
	TestFalse(TEXT("A finished supporter ignores alerts until patrol"), Later.AI->ReceiveAllyAlert(*Sender.Enemy, *Player, SeenLocation));

	// 빙의 해제·사망 정리.
	TestTrue(TEXT("A fresh receiver accepts an alert"), Witness.AI->ReceiveAllyAlert(*Sender.Enemy, *Player, SeenLocation));
	Witness.AI->UnPossess();
	TestFalse(TEXT("Unpossess clears the alert"), Witness.AI->HasLastSeenLocationToInvestigate());
	Noisy.AI->TargetSensing->ClearNoise();
	TestTrue(TEXT("A receiver without clues accepts an alert"), Noisy.AI->ReceiveAllyAlert(*Sender.Enemy, *Player, SeenLocation));
	Noisy.Enemy->GetHealthComponent()->Kill(nullptr, nullptr);
	// 시험 월드는 BeginPlay를 돌리지 않아 사망 신호(OnEnemyDied) 연결이 없다. 컨트롤러의 사망 처리를 직접 부른다.
	Noisy.AI->OnControlledEnemyDied(nullptr);
	TestFalse(TEXT("Death clears the alert"), Noisy.AI->HasLastSeenLocationToInvestigate());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
