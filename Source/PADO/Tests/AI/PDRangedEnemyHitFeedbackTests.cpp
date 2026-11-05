#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "GameplayEffect.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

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
	TestEqual(TEXT("모션 미설정이어도 명중률 저하는 적용"), Enemy->GetHitAimPunchSpreadDegrees(), 4.0f);
	TestTrue(TEXT("모션 미설정은 피격 재생을 시작하지 않음"), Enemy->HitReaction.StartServerTime < 0.0f);

	USkeleton* Skeleton = NewObject<USkeleton>(Enemy);
	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(Enemy);
	Mesh->SetSkeleton(Skeleton);
	Enemy->GetMesh()->SetSkeletalMeshAsset(Mesh);
	const auto MakeAnimation = [Enemy, Skeleton](int32 Frames)
	{
		UAnimSequence* Animation = NewObject<UAnimSequence>(Enemy);
		Animation->SetSkeleton(Skeleton);
		Animation->GetController().InitializeModel();
		Animation->GetController().SetFrameRate(FFrameRate(30, 1), false);
		Animation->GetController().SetNumberOfFrames(Frames, false);
		Animation->AdditiveAnimType = AAT_LocalSpaceBase;
		Animation->RefPoseType = ABPT_RefPose;
		return Animation;
	};
	UAnimSequence* Front03 = MakeAnimation(30);
	UAnimSequence* Front04 = MakeAnimation(36);
	UAnimSequence* Back = MakeAnimation(24);
	UAnimSequence* NonAdditive = MakeAnimation(30);
	NonAdditive->AdditiveAnimType = AAT_None;
	UAnimSequence* WrongSkeleton = MakeAnimation(30);
	WrongSkeleton->SetSkeleton(NewObject<USkeleton>(Enemy));
	Enemy->FrontHitReactionAnimations = {nullptr, NonAdditive, WrongSkeleton};
	Enemy->HandleDamaged(Damage);
	TestTrue(TEXT("일반 모션과 다른 스켈레톤은 후보에서 제외"), Enemy->HitReaction.StartServerTime < 0.0f);
	Enemy->FrontHitReactionAnimations = {nullptr, NonAdditive, WrongSkeleton, Front03, Front04};
	Enemy->BackHitReactionAnimation = Back;
	Enemy->HandleDamaged(Damage);
	const float FirstStart = Enemy->HitReaction.StartServerTime;
	UAnimSequence* FirstAnimation = Enemy->HitReaction.Animation;
	const float FirstDuration = Enemy->HitReaction.Duration;
	TestEqual(TEXT("피격 직후 추가 퍼짐"), Enemy->GetHitAimPunchSpreadDegrees(), 4.0f);
	TestTrue(TEXT("정면은 유효한 두 모션 중 하나 선택"), FirstAnimation == Front03 || FirstAnimation == Front04);
	if (!TestNotNull(TEXT("피격 모션 선택 성공"), FirstAnimation))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	TestEqual(TEXT("재생 시간은 선택한 에셋 길이"), FirstDuration, FirstAnimation->GetPlayLength());
	TestEqual(TEXT("피격 시작에는 블렌드 가중치 0"), Enemy->GetHitReactionPlayback().Weight, 0.0f);
	Advance(0.03f);
	TestTrue(TEXT("피격 직후 Additive 가중치가 증가"), Enemy->GetHitReactionPlayback().Weight > 0.0f);
	for (int32 Pellet = 0; Pellet < 20; ++Pellet) Enemy->HandleDamaged(Damage);
	TestEqual(TEXT("같은 프레임의 펠릿은 추가 퍼짐을 누적하지 않음"), Enemy->GetHitAimPunchSpreadDegrees(), 4.0f);
	TestEqual(TEXT("연속 피격은 진행 중 움찔의 시작 시각을 덮지 않음"), Enemy->HitReaction.StartServerTime, FirstStart);
	TestTrue(TEXT("연속 피격은 모션을 교체하지 않음"), Enemy->HitReaction.Animation == FirstAnimation);
	TestEqual(TEXT("연속 피격은 강도를 누적하지 않음"), Enemy->HitReaction.Weight, 1.0f);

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
	const FPDRangedHitReactionPlayback Playing = Enemy->GetHitReactionPlayback();
	TestTrue(TEXT("재생 위치는 시작 시각 이후 경과 시간"), FMath::IsNearlyEqual(Playing.Position, 0.13f, 0.001f));
	TestEqual(TEXT("블렌드 인 이후 전체 가중치"), Playing.Weight, 1.0f);
	const FPDRangedHitReactionState SavedReaction = Enemy->HitReaction;
	// 복제될 상태를 뒤늦게 전달했을 때의 평가다. 실제 네트워크 송수신 테스트는 아니다.
	APDRangedEnemy* Observer = World->SpawnActor<APDRangedEnemy>(Spawn);
	if (TestNotNull(TEXT("늦은 수신 평가 액터"), Observer))
	{
		Observer->HitReaction = SavedReaction;
		const FPDRangedHitReactionPlayback Received = Observer->GetHitReactionPlayback();
		TestTrue(TEXT("늦게 받은 모션은 같은 에셋"), Received.Animation == Playing.Animation);
		TestEqual(TEXT("늦은 수신은 처음부터 재생하지 않음"), Received.Position, Playing.Position);
		TestEqual(TEXT("늦은 수신의 가중치는 동일"), Received.Weight, Playing.Weight);
	}
	Advance(FirstDuration);
	TestEqual(TEXT("모션 종료 뒤 가중치 0"), Enemy->GetHitReactionPlayback().Weight, 0.0f);
	TestEqual(TEXT("종료 후 재생 위치는 끝에 고정"), Enemy->GetHitReactionPlayback().Position, FirstDuration);
	if (Observer) TestEqual(TEXT("만료된 복제 상태는 다시 재생하지 않음"), Observer->GetHitReactionPlayback().Weight, 0.0f);
	// 월드 시간이 모션 길이보다 커진 뒤, 음수 시작 시각 없이 종료 직전 수신을 재현한다.
	Enemy->HitReaction.StartServerTime = Enemy->GetHitFeedbackServerTime() - FirstDuration + 0.05f;
	TestTrue(TEXT("모션 끝에서는 블렌드 아웃"), FMath::IsNearlyEqual(Enemy->GetHitReactionPlayback().Weight, 0.5f, 0.001f));
	Enemy->HitReaction.StartServerTime = Enemy->GetHitFeedbackServerTime() + 0.1f;
	TestEqual(TEXT("미래 시작 시각은 재생하지 않음"), Enemy->GetHitReactionPlayback().Weight, 0.0f);
	TestEqual(TEXT("미래 시작 시각의 재생 위치는 0"), Enemy->GetHitReactionPlayback().Position, 0.0f);
	Enemy->HitReaction = SavedReaction;
	Attacker->SetActorLocation(FVector(-500, 0, 0));
	Enemy->HandleDamaged(Damage);
	TestTrue(TEXT("간격 이후 피격은 새 움찔 생성"), Enemy->HitReaction.StartServerTime > FirstStart);
	TestTrue(TEXT("후방 공격은 후방 모션 선택"), Enemy->HitReaction.Animation == Back);
	Advance(Back->GetPlayLength() + 0.01f);
	Enemy->BackHitReactionAnimation = NonAdditive;
	Enemy->HandleDamaged(Damage);
	TestTrue(TEXT("유효하지 않은 후방 모션은 정면으로 대체"), Enemy->HitReaction.Animation == Front03 || Enemy->HitReaction.Animation == Front04);
	Advance(Enemy->HitReaction.Duration + 0.01f);
	TestEqual(TEXT("회복 완료 뒤 추가 퍼짐 제거"), Enemy->GetHitAimPunchSpreadDegrees(), 0.0f);
	TestEqual(TEXT("만료된 피격 상태는 뒤늦게 다시 재생하지 않음"), Enemy->GetHitReactionPlayback().Weight, 0.0f);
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
	TestTrue(TEXT("사망 시 피격 모션 참조 정리"), Enemy->HitReaction.Animation == nullptr);
	TestEqual(TEXT("사망 후 피격 가중치 0"), Enemy->GetHitReactionPlayback().Weight, 0.0f);
	Enemy->HandleDamaged(Damage);
	TestTrue(TEXT("사망 처리 후 늦은 피해 알림은 반응을 재시작하지 않음"), Enemy->HitReaction.StartServerTime < 0.0f);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
