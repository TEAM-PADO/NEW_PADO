#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/AI/PDOctoTestUtils.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "AI/Boss/Octo/PDOctoAIController.h"
#include "AI/Boss/Octo/PDOctoAttackComponent.h"
#include "AI/Boss/Octo/PDOctoConfigData.h"
#include "AI/Boss/Octo/PDOctoStateTreeTasks.h"
#include "AI/Boss/PDBossArena.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoSelectionTest, "PADO.AI.Octo.Selection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 옥토 다인전 표적·패턴 선택(D10):
 * 표적 점수(거리 → 근접 위협 → 최근 피해 순으로 커짐, 시간 창 밖 피해 무시), 최소 유지시간, 가려진 표적 즉시 교체,
 * 패턴 선택(공격 사이 휴식, 근접 우선, 가중치 추첨, 직전 패턴 제외·유일하면 허용, 가중치 0 제외), Octo Selected Attack 조건.
 * 대역: 지각 대신 보이는 목록, 공격별 시작 조건 대신 시작 가능 목록, 피격 대신 피해 기록을 직접 넣는다.
 * 범위 밖: 공격별 시작 조건 자체(각 공격 테스트), 실제 피격 이벤트, StateTree 실행·전환.
 */
bool FPDOctoSelectionTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = PDOctoTestUtils::SpawnOcto(*World, Octo);
	APDBossArena* Arena = World->SpawnActor<APDBossArena>(Spawn);
	// 옥토는 원점. Near가 Far보다 가깝다.
	ATPSCharacterBase* Near = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1000, 0, 0));
	ATPSCharacterBase* Far = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(2000, 0, 0));
	UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	if (!AI || !Octo || !Arena || !Near || !Far || !Attack)
	{
		AddError(TEXT("Octo selection test actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDOctoConfigData* Config = NewObject<UPDOctoConfigData>(GetTransientPackage());
	Octo->Arena = Arena;
	Octo->Config = Config;
	Octo->DispatchBeginPlay();
	const double Now = World->GetTimeSeconds();
	AI->SetVisibleActorsForTests({Near, Far});

	// ---- 표적 점수 ----
	TestTrue(TEXT("Without damage the nearer player scores higher"), AI->SelectBestTarget() == Near);
	AI->RecentDamage.Add({Far, Now, 50.0f});
	TestEqual(TEXT("Recent damage is summed"), AI->GetRecentDamage(Far), 50.0f, 0.01f);
	TestTrue(TEXT("The recent attacker outranks distance"), AI->SelectBestTarget() == Far);

	// 근접 위협: Near를 근접 시작 거리 안으로 옮긴다. 최근 공격자(3점)가 근접 위협(2점)보다 앞선다.
	float OctoRadius = 0.0f;
	float OctoHalfHeight = 0.0f;
	Octo->GetSimpleCollisionCylinder(OctoRadius, OctoHalfHeight);
	float PlayerRadius = 0.0f;
	float PlayerHalfHeight = 0.0f;
	Near->GetSimpleCollisionCylinder(PlayerRadius, PlayerHalfHeight);
	Near->SetActorLocation(FVector(OctoRadius + PlayerRadius + Config->MeleeStartRange * 0.5f, 0, 0));
	const float NearScore = AI->ScoreTarget(*Near, 50.0f);
	TestTrue(TEXT("A player in melee range gets the threat score"), NearScore > Config->TargetMeleeThreatScore);
	TestTrue(TEXT("The recent attacker still outranks the melee threat"), AI->SelectBestTarget() == Far);
	AI->RecentDamage.Add({Near, Now, 50.0f});
	TestTrue(TEXT("Equal damage: the melee threat wins"), AI->SelectBestTarget() == Near);

	// 시간 창 밖의 피해는 세지 않는다.
	AI->RecentDamage.Reset();
	AI->RecentDamage.Add({Far, Now - Config->RecentDamageWindowSeconds - 1.0, 500.0f});
	TestEqual(TEXT("Old damage is ignored"), AI->GetRecentDamage(Far), 0.0f, 0.01f);
	TestTrue(TEXT("Without recent damage the melee threat wins"), AI->SelectBestTarget() == Near);

	// ---- 최소 유지시간 ----
	Near->SetActorLocation(FVector(1000, 0, 0));
	AI->SetCurrentTarget(Near);
	AI->RecentDamage.Reset();
	AI->RecentDamage.Add({Far, Now, 100.0f});
	TestTrue(TEXT("Far scores higher now"), AI->SelectBestTarget() == Far);
	TestTrue(TEXT("The target is kept during the hold time"), AI->UpdateCombatTarget() == Near);
	AI->TargetChosenTime = Now - Config->TargetHoldSeconds - 0.1;
	TestTrue(TEXT("After the hold time the best target is chosen"), AI->UpdateCombatTarget() == Far);
	TestTrue(TEXT("Switching restarts the hold time"), !AI->IsTargetHoldOver());

	// 가려진 표적은 유지시간과 관계없이 바로 바꾼다.
	AI->SetVisibleActorsForTests({Near});
	TestTrue(TEXT("A hidden target is replaced at once"), AI->UpdateCombatTarget() == Near);
	AI->SetVisibleActorsForTests({});
	TestNull(TEXT("No visible player means no target update"), AI->UpdateCombatTarget());
	AI->SetVisibleActorsForTests({Near, Far});
	AI->SetCurrentTarget(Near);

	// ---- 패턴 선택 ----
	const auto Choose = [AI](const float Roll) { return AI->ChooseAttack(Roll); };
	AI->SetAttackAvailabilityForTests({EPDOctoAttackType::Melee, EPDOctoAttackType::Charge});
	TestTrue(TEXT("Melee comes first"), Choose(0.99f) == EPDOctoAttackType::Melee);

	Attack->LastAttackEndTime = static_cast<float>(Now);
	TestTrue(TEXT("Rest after an attack"), Choose(0.0f) == EPDOctoAttackType::None);
	Attack->LastAttackEndTime = static_cast<float>(Now - Config->AttackRestSeconds - 0.1);

	// 가중치: 돌진 1.0, 도약 1.0, 투척 0.7(합 2.7).
	AI->SetAttackAvailabilityForTests({EPDOctoAttackType::Charge, EPDOctoAttackType::Leap, EPDOctoAttackType::Throw});
	TestTrue(TEXT("Low roll picks the charge"), Choose(0.0f) == EPDOctoAttackType::Charge);
	TestTrue(TEXT("Middle roll picks the leap"), Choose(0.5f) == EPDOctoAttackType::Leap);
	TestTrue(TEXT("High roll picks the throw"), Choose(0.99f) == EPDOctoAttackType::Throw);

	Attack->LastAttackType = EPDOctoAttackType::Charge;
	TestTrue(TEXT("The last pattern is skipped"), Choose(0.0f) == EPDOctoAttackType::Leap);
	AI->SetAttackAvailabilityForTests({EPDOctoAttackType::Charge});
	TestTrue(TEXT("The last pattern repeats when it is the only one"), Choose(0.0f) == EPDOctoAttackType::Charge);
	Attack->LastAttackType = EPDOctoAttackType::Melee;
	AI->SetAttackAvailabilityForTests({EPDOctoAttackType::Melee});
	TestTrue(TEXT("Melee may repeat"), Choose(0.0f) == EPDOctoAttackType::Melee);

	Config->LeapWeight = 0.0f;
	AI->SetAttackAvailabilityForTests({EPDOctoAttackType::Leap});
	TestTrue(TEXT("Zero weight is never picked"), Choose(0.0f) == EPDOctoAttackType::None);
	AI->SetAttackAvailabilityForTests({});
	TestTrue(TEXT("Nothing to start means none"), Choose(0.0f) == EPDOctoAttackType::None);

	// 고른 공격을 조건이 읽고, 공격 상태 시작·추격 진입 때 지운다.
	AI->SelectedAttack = EPDOctoAttackType::Throw;
	TestTrue(TEXT("The condition accepts the selected attack"), FPDOctoSelectedAttackCondition::Test(*AI, EPDOctoAttackType::Throw));
	TestFalse(TEXT("Other attacks are not selected"), FPDOctoSelectedAttackCondition::Test(*AI, EPDOctoAttackType::Charge));
	AI->ClearSelectedAttack();
	TestFalse(TEXT("A cleared selection matches nothing"), FPDOctoSelectedAttackCondition::Test(*AI, EPDOctoAttackType::Throw));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
