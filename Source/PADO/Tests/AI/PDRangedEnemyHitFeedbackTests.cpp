#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "GameplayEffect.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyHitFeedbackTest, "PADO.AI.RangedEnemy.HitFeedback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRangedEnemyHitFeedbackTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("피격 피드백 시험 월드"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* Enemy = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemyController* AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	ACharacter* Attacker = World->SpawnActor<ACharacter>(Spawn);
	if (!Enemy || !AI || !Attacker)
	{
		AddError(TEXT("피격 피드백 시험 액터 생성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	AI->SetPawn(Enemy); // StateTree 에셋을 실행하지 않는다.
	Attacker->SetActorLocation(FVector(500, 0, 0));
	const auto Advance = [World](float Seconds)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, Seconds);
	};
	FGameplayEffectSpec Spec;
	FPDDamageEvent Damage(Spec);
	Damage.Instigator = Attacker;
	Damage.OldHealth = 100.0f;
	Damage.NewHealth = 100.0f;
	Enemy->HandleDamaged(Damage);
	TestEqual(TEXT("0 피해는 퍼짐을 만들지 않음"), Enemy->GetHitAimPunchSpreadDegrees(), 0.0f);
	TestTrue(TEXT("0 피해는 움찔을 만들지 않음"), Enemy->HitReaction.StartServerTime < 0.0f);

	Damage.Damage = 10.0f;
	Damage.NewHealth = 90.0f;
	Enemy->HandleDamaged(Damage);
	const float FirstStart = Enemy->HitReaction.StartServerTime;
	const FRotator FirstRotation = Enemy->HitReaction.Rotation;
	TestEqual(TEXT("피격 직후 추가 퍼짐"), Enemy->GetHitAimPunchSpreadDegrees(), 4.0f);
	TestTrue(TEXT("공격 반대 방향으로 기울기 생성"), !FirstRotation.IsNearlyZero());
	TestTrue(TEXT("반응 최대 기울기 제한"), FMath::RadiansToDegrees(FirstRotation.Quaternion().GetAngle()) <= 5.01f);
	Advance(0.03f);
	TestTrue(TEXT("피격 직후 상체 보정이 나타남"), !Enemy->GetHitReactionRotation().IsNearlyZero());
	for (int32 Pellet = 0; Pellet < 20; ++Pellet) Enemy->HandleDamaged(Damage);
	TestEqual(TEXT("같은 프레임의 펠릿은 추가 퍼짐을 누적하지 않음"), Enemy->GetHitAimPunchSpreadDegrees(), 4.0f);
	TestEqual(TEXT("연속 피격은 진행 중 움찔의 시작 시각을 덮지 않음"), Enemy->HitReaction.StartServerTime, FirstStart);
	TestTrue(TEXT("연속 피격은 움찔 크기를 누적하지 않음"), Enemy->HitReaction.Rotation.Equals(FirstRotation));

	AI->SetShotSpread(0.0f);
	FVector View;
	FRotator Shot;
	const FRotator ControlBefore = AI->GetControlRotation();
	AI->GetPlayerViewPoint(View, Shot);
	TestTrue(TEXT("기본 퍼짐이 0이어도 피격 추가 퍼짐이 실제 조준에 반영됨"),
		!Shot.Equals(AI->GetControlRotation(), UE_SMALL_NUMBER));
	TestEqual(TEXT("연발 설정 변경은 피격 회복을 초기화하지 않음"), Enemy->GetHitAimPunchSpreadDegrees(), 4.0f);
	AI->ClearShotAim();
	TestEqual(TEXT("공격 종료도 피격 회복을 지우지 않음"), Enemy->GetHitAimPunchSpreadDegrees(), 4.0f);
	TestTrue(TEXT("피격 조준은 지각/몸의 기준 회전을 바꾸지 않음"), AI->GetControlRotation().Equals(ControlBefore));
	AI->SetWarningShotAim(Attacker, 10.0f, 60.0f);
	AI->GetPlayerViewPoint(View, Shot);
	FRotator NextWarning;
	AI->GetPlayerViewPoint(View, NextWarning);
	TestTrue(TEXT("머리 위 경고사격에는 피격 무작위 퍼짐을 섞지 않음"), Shot.Equals(NextWarning));
	AI->ClearShotAim();

	Advance(0.1f);
	TestTrue(TEXT("추가 퍼짐은 시간에 따라 회복"), Enemy->GetHitAimPunchSpreadDegrees() > 0.0f
		&& Enemy->GetHitAimPunchSpreadDegrees() < 4.0f);
	Advance(0.15f);
	TestTrue(TEXT("짧은 움찔 종료 뒤 기본 포즈로 복귀"), Enemy->GetHitReactionRotation().IsNearlyZero());
	Enemy->HandleDamaged(Damage);
	TestTrue(TEXT("간격 이후 피격은 새 움찔 생성"), Enemy->HitReaction.StartServerTime > FirstStart);
	for (int32 Step = 0; Step < 5; ++Step) Advance(0.1f);
	TestEqual(TEXT("회복 완료 뒤 추가 퍼짐 제거"), Enemy->GetHitAimPunchSpreadDegrees(), 0.0f);
	TestTrue(TEXT("만료된 피격 상태는 뒤늦게 다시 재생하지 않음"), Enemy->GetHitReactionRotation().IsNearlyZero());
	const float LastStart = Enemy->HitReaction.StartServerTime;
	Damage.NewHealth = 0.0f;
	Enemy->HandleDamaged(Damage);
	TestEqual(TEXT("치명타는 새 움찔을 만들지 않음"), Enemy->HitReaction.StartServerTime, LastStart);
	TestEqual(TEXT("치명타는 정확도 저하를 다시 시작하지 않음"), Enemy->GetHitAimPunchSpreadDegrees(), 0.0f);

	Damage.NewHealth = 90.0f;
	Enemy->HandleDamaged(Damage);
	Enemy->HandleLifeStateChanged(EPDLifeState::Alive, EPDLifeState::Dead);
	TestEqual(TEXT("사망 시 정확도 저하 정리"), Enemy->GetHitAimPunchSpreadDegrees(), 0.0f);
	TestTrue(TEXT("사망 시 움찔 정리"), Enemy->HitReaction.StartServerTime < 0.0f);
	Enemy->HandleDamaged(Damage);
	TestTrue(TEXT("사망 처리 후 늦은 피해 알림은 반응을 재시작하지 않음"), Enemy->HitReaction.StartServerTime < 0.0f);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
