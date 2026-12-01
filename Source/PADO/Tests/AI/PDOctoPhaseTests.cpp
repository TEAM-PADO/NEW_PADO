#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/AI/PDOctoTestUtils.h"
#include "AI/Boss/Octo/PDOcto.h"
#include "AI/Boss/Octo/PDOctoAIController.h"
#include "AI/Boss/Octo/PDOctoAttackComponent.h"
#include "AI/Boss/Octo/PDOctoConfigData.h"
#include "AI/Boss/Octo/PDOctoPhaseComponent.h"
#include "AI/Boss/Octo/PDOctoStateTreeTasks.h"
#include "AI/Boss/PDBossArena.h"
#include "AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Particles/ParticleSystem.h"
#include "TPSCharacterBase.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDOctoPhaseTest, "PADO.AI.Octo.Phase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 옥토 2페이즈(D11~D14):
 * 2페이즈 설정 배율(실행 속도·패턴별 범위/피해·돌 비행), HP 임계 예약(사망 우선·한 번만), 예약 중 공격 선택 없음·변신 준비 조건,
 * 변신 시작(Transform 단계·무적: 공용 피해 GE 거부), 변신 끝(2페이즈 크기·설정·무적 해제·재개 대기), 정지로 일찍 끝남, 귀환 초기화.
 * 대역: 피해 이벤트 대신 임계 검사 함수를 부르고, 시간 경과는 시작 시각을 앞당겨 흉내 낸다.
 * 범위 밖: 벽 근처 성장 자리 찾기(지형 필요), 동작·FX·색·오라, 복제, StateTree 실행.
 */
bool FPDOctoPhaseTest::RunTest(const FString& Parameters)
{
	// ---- 2페이즈 설정 배율 ----
	UPDOctoConfigData* Base = NewObject<UPDOctoConfigData>(GetTransientPackage());
	const UPDOctoConfigData* Phase2 = UPDOctoConfigData::MakePhase2Config(*Base, GetTransientPackage());
	if (!TestNotNull(TEXT("Phase 2 config"), Phase2)) return false;
	const float Speed = Base->Phase2ExecutionSpeedScale;
	TestEqual(TEXT("Faster melee chain"), Phase2->MeleeSecondStrikeSeconds, Base->MeleeSecondStrikeSeconds / Speed, 0.001f);
	TestEqual(TEXT("Same melee windup"), Phase2->MeleeWindupSeconds, Base->MeleeWindupSeconds, 0.001f);
	TestEqual(TEXT("Same melee recovery"), Phase2->MeleeRecoverySeconds, Base->MeleeRecoverySeconds, 0.001f);
	TestEqual(TEXT("Faster charge"), Phase2->ChargeSpeed, Base->ChargeSpeed * Speed, 0.01f);
	TestEqual(TEXT("Charge motion rate follows speed and size"), Phase2->ChargeRollRate,
		Base->ChargeRollRate * Speed / Base->Phase2GrowthScale, 0.001f);
	TestEqual(TEXT("Body FX grow with the body"), Phase2->ChargeFootstepFX.Scale, Base->ChargeFootstepFX.Scale * Base->Phase2GrowthScale, 0.001f);
	TestEqual(TEXT("Shorter leap flight"), Phase2->LeapFlightSeconds, Base->LeapFlightSeconds / Speed, 0.001f);
	TestEqual(TEXT("Same rock aim"), Phase2->RockAimSeconds, Base->RockAimSeconds, 0.001f);
	TestEqual(TEXT("Faster rock flight"), Phase2->RockGravity, Base->RockGravity * Speed * Speed, 0.1f);
	TestEqual(TEXT("Wider melee start"), Phase2->MeleeStartRange, Base->MeleeStartRange * Base->Phase2MeleeRangeScale, 0.01f);
	TestEqual(TEXT("Stronger finisher"), Phase2->MeleeFinisherStrike.Effect.Damage,
		Base->MeleeFinisherStrike.Effect.Damage * Base->Phase2MeleeDamageScale, 0.01f);
	TestEqual(TEXT("Same finisher knockback"), Phase2->MeleeFinisherStrike.Effect.KnockbackHorizontalSpeed,
		Base->MeleeFinisherStrike.Effect.KnockbackHorizontalSpeed, 0.01f);
	TestEqual(TEXT("Stronger charge"), Phase2->ChargeEffect.Damage, Base->ChargeEffect.Damage * Base->Phase2ChargeDamageScale, 0.01f);
	TestEqual(TEXT("Wider leap landing"), Phase2->LeapStrike.Radius, Base->LeapStrike.Radius * Base->Phase2LeapRangeScale, 0.01f);
	TestEqual(TEXT("Same rock impact radius"), Phase2->RockImpact.Radius, Base->RockImpact.Radius * Base->Phase2RockRangeScale, 0.01f);
	TestEqual(TEXT("Stronger rock impact"), Phase2->RockImpact.Effect.Damage,
		Base->RockImpact.Effect.Damage * Base->Phase2RockDamageScale, 0.01f);
	TestEqual(TEXT("Phase 2 eye height"), Phase2->SightEyeHeightOffset, Base->Phase2SightEyeHeightOffset, 0.01f);
	TestTrue(TEXT("Empty phase 2 FX keeps the phase 1 FX"), Phase2->MeleeStrikeFX == Base->MeleeStrikeFX);
	UPDOctoConfigData* WithFX = DuplicateObject<UPDOctoConfigData>(Base, GetTransientPackage());
	WithFX->Phase2LeapLandFX = NewObject<UParticleSystem>(GetTransientPackage());
	const UPDOctoConfigData* Phase2WithFX = UPDOctoConfigData::MakePhase2Config(*WithFX, GetTransientPackage());
	TestTrue(TEXT("Phase 2 FX replaces the leap landing FX"), Phase2WithFX && Phase2WithFX->LeapLandFX == WithFX->Phase2LeapLandFX);

	// ---- 옥토 ----
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Octo world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDOcto* Octo = nullptr;
	APDOctoAIController* AI = PDOctoTestUtils::SpawnOcto(*World, Octo);
	APDBossArena* Arena = World->SpawnActor<APDBossArena>(Spawn);
	ATPSCharacterBase* Player = PDOctoTestUtils::SpawnPossessedPlayer(*World, Spawn, FVector(1500, 0, 0));
	UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	UPDOctoPhaseComponent* Phase = Octo ? Octo->GetPhaseComponent() : nullptr;
	UPDAbilitySystemComponent* OctoASC = Octo ? Octo->GetPDAbilitySystemComponent() : nullptr;
	UPDAbilitySystemComponent* PlayerASC = Player ? PDOctoTestUtils::GetPlayerASC(*Player) : nullptr;
	if (!AI || !Octo || !Arena || !Player || !Attack || !Phase || !OctoASC || !PlayerASC)
	{
		AddError(TEXT("Octo phase test actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Octo->Arena = Arena;
	Octo->Config = Base;
	Octo->DispatchBeginPlay();
	TestTrue(TEXT("Raid init"), Octo->InitializeForRaid(1));
	// Exact damage values below assume no armor; the Octo armor itself is covered by PADO.AI.CarcassBalance.
	if (UAbilitySystemComponent* ArmorASC = Octo->GetAbilitySystemComponent())
		ArmorASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 0.0f);
	AI->SetVisibleActorsForTests({Player});
	AI->SetCurrentTarget(Player);
	const UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	const float BaseRadius = Capsule->GetUnscaledCapsuleRadius();
	const float BaseHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
	const FVector BaseMeshScale = Octo->GetMesh()->GetRelativeScale3D();
	const FVector StartLocation = Octo->GetActorLocation();
	const auto GetHealth = [OctoASC]() { return OctoASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()); };

	// ---- 예약 ----
	Phase->CheckTransformThreshold(600.0f, 1000.0f);
	TestFalse(TEXT("Above the threshold"), Phase->IsTransformPending());
	Phase->CheckTransformThreshold(0.0f, 1000.0f);
	TestFalse(TEXT("Death comes first"), Phase->IsTransformPending());
	Phase->CheckTransformThreshold(500.0f, 1000.0f);
	TestTrue(TEXT("Reserved at the threshold"), Phase->IsTransformPending());
	TestTrue(TEXT("Still phase 1 while reserved"), Phase->GetPhase() == EPDOctoPhase::Phase1);

	AI->SetAttackAvailabilityForTests({EPDOctoAttackType::Melee, EPDOctoAttackType::Charge});
	TestTrue(TEXT("No new attack while reserved"), AI->ChooseAttack(0.0f) == EPDOctoAttackType::None);
	TestTrue(TEXT("Transform is ready between attacks"), FPDOctoTransformReadyCondition::Test(*AI));

	// ---- 변신 시작 ----
	TestTrue(TEXT("Transform starts"), FPDOctoTransformTask::Begin(*AI));
	TestTrue(TEXT("Transforming"), Phase->IsTransforming() && !Phase->IsTransformPending());
	TestTrue(TEXT("Transform uses the attack frame"), Attack->GetAttackState().Type == EPDOctoAttackType::Transform);
	TestFalse(TEXT("Not ready again while transforming"), FPDOctoTransformReadyCondition::Test(*AI));
	TestTrue(TEXT("No new attack while transforming"), AI->ChooseAttack(0.0f) == EPDOctoAttackType::None);
	const float HealthBefore = GetHealth();
	TestFalse(TEXT("Damage is refused while transforming"), UPDGE_Damage::ApplyDamage(*PlayerASC, *OctoASC, 50.0f, Player));
	TestEqual(TEXT("Health unchanged while transforming"), GetHealth(), HealthBefore, 0.01f);
	TestTrue(TEXT("Transform is not over yet"), FPDOctoTransformTask::Step(*AI) == EStateTreeRunStatus::Running);

	// ---- 변신 끝 ----
	Phase->State.TransformStartServerTime -= Base->TransformSeconds + 0.1f;
	TestTrue(TEXT("Transform completes"), Phase->TryCompleteTransform());
	TestTrue(TEXT("Phase 2"), Phase->IsPhase2());
	const float Growth = Base->Phase2GrowthScale;
	TestEqual(TEXT("Capsule radius grows"), Capsule->GetUnscaledCapsuleRadius(), BaseRadius * Growth, 0.01f);
	TestEqual(TEXT("Capsule height grows"), Capsule->GetUnscaledCapsuleHalfHeight(), BaseHalfHeight * Growth, 0.01f);
	TestTrue(TEXT("Mesh grows"), Octo->GetMesh()->GetRelativeScale3D().Equals(BaseMeshScale * Growth, 0.001f));
	TestEqual(TEXT("Feet stay on the floor"), static_cast<float>(Octo->GetActorLocation().Z - StartLocation.Z),
		BaseHalfHeight * (Growth - 1.0f), 0.1f);
	TestEqual(TEXT("Octo uses the phase 2 config"), Octo->GetConfig().ChargeSpeed, Base->ChargeSpeed * Base->Phase2ExecutionSpeedScale, 0.01f);
	TestTrue(TEXT("Damage applies after the transform"), UPDGE_Damage::ApplyDamage(*PlayerASC, *OctoASC, 50.0f, Player));
	TestEqual(TEXT("Health drops after the transform"), GetHealth(), HealthBefore - 50.0f, 0.01f);
	TestFalse(TEXT("Resume wait"), Phase->IsResumeWaitOver());
	TestTrue(TEXT("Task waits for the resume"), FPDOctoTransformTask::Step(*AI) == EStateTreeRunStatus::Running);
	Phase->Phase2StartTime -= Base->TransformResumeSeconds + 0.1;
	TestTrue(TEXT("Task completes after the resume wait"), FPDOctoTransformTask::Step(*AI) == EStateTreeRunStatus::Succeeded);
	Phase->CheckTransformThreshold(100.0f, 1000.0f);
	TestFalse(TEXT("Only one transform"), Phase->IsTransformPending());

	// ---- 귀환 초기화 ----
	Phase->ResetPhase();
	TestTrue(TEXT("Back to phase 1"), Phase->GetPhase() == EPDOctoPhase::Phase1);
	TestEqual(TEXT("Capsule back"), Capsule->GetUnscaledCapsuleRadius(), BaseRadius, 0.01f);
	TestTrue(TEXT("Mesh back"), Octo->GetMesh()->GetRelativeScale3D().Equals(BaseMeshScale, 0.001f));
	TestEqual(TEXT("Feet stay on the floor after the reset"), static_cast<float>(Octo->GetActorLocation().Z), static_cast<float>(StartLocation.Z), 0.1f);
	TestEqual(TEXT("Base config again"), Octo->GetConfig().ChargeSpeed, Base->ChargeSpeed, 0.01f);

	// ---- 정지로 일찍 끝남: 2페이즈 크기로 바로 맞추고 무적을 푼다 ----
	Phase->CheckTransformThreshold(400.0f, 1000.0f);
	TestTrue(TEXT("Transform again after the reset"), Phase->IsTransformPending() && Phase->BeginTransform());
	// 레이드 종료가 보스 정지(StopBossActions)를 부른다.
	Octo->EndBossRaid();
	TestTrue(TEXT("Stopped transform ends in phase 2"), Phase->IsPhase2());
	TestEqual(TEXT("Full size after the stop"), Capsule->GetUnscaledCapsuleRadius(), BaseRadius * Growth, 0.01f);
	TestFalse(TEXT("Transform attack cleared"), Attack->IsAttacking());
	TestTrue(TEXT("Damage applies after the stop"), UPDGE_Damage::ApplyDamage(*PlayerASC, *OctoASC, 10.0f, Player));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
