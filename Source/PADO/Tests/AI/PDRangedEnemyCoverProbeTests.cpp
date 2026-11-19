#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Character.h"
#include "PADO/Core/PDCollisionChannels.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyCoverProbeTest, "PADO.AI.RangedEnemy.CoverProbes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 6점 엄폐 가림 판정(머리·몸통·좌우 팔꿈치·좌우 무릎)과 유지 중 노출 유예.
 * 위협은 +X 쪽 10m, 눈높이 150cm. 숨는 위치(발밑)는 원점이고 사냥꾼 액터 위치·회전과 무관하게 평가한다.
 * 한계: 검사점은 대표 위치다. 실제 메시·웅크림 모션에서 몸이 실제로 가려지는지는 PIE(pd.AI.CoverDebug 3)로 확인한다.
 */
bool FPDRangedEnemyCoverProbeTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Cover probe world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* Enemy = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemyController* AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	if (!Enemy || !AI)
	{
		AddError(TEXT("Cover probe actors could not be spawned"));
		return false;
	}
	AI->SetPawn(Enemy);
	// 후보 평가는 현재 액터 위치·방향을 쓰지 않는다. 일부러 다른 곳에서 다른 방향을 보게 둔다.
	Enemy->SetActorLocationAndRotation(FVector(-3000, 2000, 500), FRotator(0, 135, 0));

	auto SpawnBox = [World, &Spawn](const FVector& Center, const FVector& Extent)
	{
		AActor* Box = World->SpawnActor<AActor>(Spawn);
		UBoxComponent* Shape = NewObject<UBoxComponent>(Box);
		Box->SetRootComponent(Shape);
		Shape->SetBoxExtent(Extent);
		Shape->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Shape->SetCollisionResponseToAllChannels(ECR_Block);
		Shape->RegisterComponent();
		Box->SetActorLocation(Center);
		return Box;
	};
	const FVector Hide = FVector::ZeroVector;
	const FVector Threat(1000, 0, 150);
	FName Failure;
	auto Check = [&](const EPDAICoverPosture Posture)
	{
		Failure = NAME_None;
		return AI->GetCoverComponent()->IsHiddenFromThreat(Hide, Threat, Posture, nullptr, &Failure);
	};
	auto FailureContains = [&Failure](const TCHAR* Text) { return Failure.ToString().Contains(Text); };

	// 기본 배치: 기립 캡슐 176cm(반높이 88) 기준 머리 158·몸통 88·팔꿈치 106(±35)·무릎 49(±15)cm.
	TestTrue(TEXT("Open ground exposes the standing body"), !Check(EPDAICoverPosture::Standing));

	// 1) 충분히 넓고 높은 벽: 기립 6점이 모두 가려진다.
	{
		AActor* Wall = SpawnBox(FVector(70, 0, 150), FVector(10, 200, 150));
		TestTrue(TEXT("Wide tall wall hides all six standing probes"), Check(EPDAICoverPosture::Standing));
		Wall->Destroy();
	}
	// 2) 머리·몸통 중앙만 가리는 좁은 기둥(폭 20cm): 기존 2점은 통과했을 조건이지만 팔꿈치 노출로 탈락한다.
	{
		AActor* Pillar = SpawnBox(FVector(70, 0, 150), FVector(10, 10, 150));
		TestFalse(TEXT("Narrow pillar is not standing cover"), Check(EPDAICoverPosture::Standing));
		TestTrue(TEXT("Head and torso pass; the first failure is an elbow"), FailureContains(TEXT("Elbow")) && FailureContains(TEXT("Exposed")));
		Pillar->Destroy();
	}
	// 3) 낮고 넓은 엄폐물(높이 100cm, 캡슐에서 40cm): 기립은 탈락, 웅크림은 6점 가림과 벽 거리 조건을 만족해 통과.
	{
		AActor* LowWall = SpawnBox(FVector(50, 0, 50), FVector(10, 200, 50));
		TestFalse(TEXT("Low wall does not hide a standing body"), Check(EPDAICoverPosture::Standing));
		TestTrue(TEXT("Low wall hides all six crouching probes"), Check(EPDAICoverPosture::Crouching));
		LowWall->Destroy();
		// 7-a) 같은 높이라도 벽이 캡슐에서 멀면(기존 웅크림 벽 거리 조건) 탈락한다.
		AActor* FarWall = SpawnBox(FVector(250, 0, 50), FVector(10, 200, 50));
		TestFalse(TEXT("Crouch cover keeps the wall distance rule"), Check(EPDAICoverPosture::Crouching));
		TestTrue(TEXT("Far wall reports WallTooFar"), FailureContains(TEXT("WallTooFar")));
		FarWall->Destroy();
	}
	// 4) 아래가 뚫린 엄폐물(바닥 60cm 위부터): 머리·몸통·팔꿈치는 가려도 무릎이 드러나 탈락한다.
	{
		AActor* Panel = SpawnBox(FVector(50, 0, 140), FVector(10, 200, 80));
		TestFalse(TEXT("Open-bottom cover is not standing cover"), Check(EPDAICoverPosture::Standing));
		TestTrue(TEXT("Open-bottom cover exposes a knee"), FailureContains(TEXT("ExposedLeftKnee")) || FailureContains(TEXT("ExposedRightKnee")));
		Panel->Destroy();
	}
	// 5) 한쪽 가장자리 노출: 위협을 바라볼 때 왼쪽(-Y)이나 오른쪽(+Y) 팔꿈치가 벽 끝 밖으로 나오면 탈락한다.
	{
		AActor* RightSideWall = SpawnBox(FVector(70, 80, 150), FVector(10, 100, 150));
		TestFalse(TEXT("Left edge exposure fails"), Check(EPDAICoverPosture::Standing));
		TestTrue(TEXT("Left elbow is the exposed probe"), FailureContains(TEXT("ExposedLeftElbow")));
		RightSideWall->Destroy();
		AActor* LeftSideWall = SpawnBox(FVector(70, -80, 150), FVector(10, 100, 150));
		TestFalse(TEXT("Right edge exposure fails"), Check(EPDAICoverPosture::Standing));
		TestTrue(TEXT("Right elbow is the exposed probe"), FailureContains(TEXT("ExposedRightElbow")));
		LeftSideWall->Destroy();
	}
	// 7-b) 웅크림 검사점이 장애물 안에서 시작하면 엄폐로 보지 않는다(기존 조건).
	{
		AActor* LowWall = SpawnBox(FVector(50, 0, 50), FVector(10, 200, 50));
		AActor* Inside = SpawnBox(FVector(0, 0, 40), FVector(8, 8, 8));
		TestFalse(TEXT("A probe starting inside an obstacle is not hidden"), Check(EPDAICoverPosture::Crouching));
		TestTrue(TEXT("Inside start reports InsideObstacle"), FailureContains(TEXT("InsideObstacle")));
		Inside->Destroy();
		LowWall->Destroy();
	}

	// 6) 유지 중 노출 유예(기본 0.3초): 짧은 노출은 유지, 다시 가려지면 초기화, 연속 노출이 유예를 넘으면 무효화.
	AActor* Wall = SpawnBox(FVector(70, 0, 150), FVector(10, 200, 150));
	FPDAICoverSelection Held;
	Held.HideLocation = Hide;
	Held.HidePosture = EPDAICoverPosture::Standing;
	const FVector SideThreat(0, 1000, 150);
	auto Advance = [World](const float Seconds)
	{
		for (int32 Step = 0; Step < FMath::RoundToInt(Seconds * 20.0f); ++Step) World->Tick(LEVELTICK_TimeOnly, 0.05f);
	};
	FPDAICoverHoldState State;
	auto Hold = [&](const FVector& Eye) { return AI->GetCoverComponent()->IsHeldCoverStillHidden(Held, Eye, nullptr, State, TEXT("Test")); };
	TestEqual(TEXT("Default exposure grace"), AI->CoverExposureGraceSeconds, 0.3f);
	TestTrue(TEXT("Hidden cover stays"), Hold(Threat));
	TestTrue(TEXT("Hidden cover has no exposure timer"), State.ExposedSince < 0.0f);
	TestTrue(TEXT("Hidden check records the covering wall"), State.Blockers.Num() == 1 && State.Blockers[0].Get() == Wall->GetRootComponent());
	// 관측된 위협 위치가 바뀌어 생긴 노출(가장자리에서 표적이 조금 움직임)만 유예한다.
	TestTrue(TEXT("First exposure is held during the grace"), Hold(SideThreat));
	TestTrue(TEXT("Exposure timer starts"), State.ExposedSince >= 0.0f);
	Advance(0.2f);
	TestTrue(TEXT("Short exposure is still held"), Hold(SideThreat));
	TestTrue(TEXT("Hidden again keeps the cover"), Hold(Threat));
	TestTrue(TEXT("Hidden again resets the exposure timer"), State.ExposedSince < 0.0f);
	TestTrue(TEXT("New exposure starts a fresh grace"), Hold(SideThreat));
	Advance(0.2f);
	TestTrue(TEXT("Fresh grace is not shortened by the earlier exposure"), Hold(SideThreat));
	Advance(0.2f);
	TestFalse(TEXT("Continuous exposure past the grace invalidates the cover"), Hold(SideThreat));

	// 엄폐물 소실은 위협 위치와 무관하게 유예하지 않는다. 기준은 확정 시점(BeginCoverHold)에 저장되므로
	// 확정 직후 첫 재검사 전에 사라져도 같다.
	AI->GetCoverComponent()->BeginCoverHold(State, Held, Threat, nullptr);
	TestTrue(TEXT("Confirming the cover stores the threat baseline"), State.HiddenThreatEye.IsSet() && State.ExposedSince < 0.0f);
	TestTrue(TEXT("Confirming the cover stores the covering wall"), State.Blockers.Num() == 1);
	Wall->SetActorEnableCollision(false);
	TestFalse(TEXT("Cover lost before the first re-check is not delayed"), Hold(Threat));
	Wall->SetActorEnableCollision(true);
	AI->GetCoverComponent()->BeginCoverHold(State, Held, Threat, nullptr);
	Wall->SetActorEnableCollision(false);
	TestFalse(TEXT("Cover lost while the threat also moves is not delayed"), Hold(SideThreat));
	Wall->SetActorEnableCollision(true);
	AI->GetCoverComponent()->BeginCoverHold(State, Held, Threat, nullptr);
	UBoxComponent* WallShape = CastChecked<UBoxComponent>(Wall->GetRootComponent());
	WallShape->SetCollisionResponseToChannel(PDCollisionChannel::Weapon, ECR_Ignore);
	TestFalse(TEXT("Cover that stops blocking shots is lost immediately"), Hold(SideThreat));
	WallShape->SetCollisionResponseToChannel(PDCollisionChannel::Weapon, ECR_Block);
	AActor* Destroyed = SpawnBox(FVector(70, 0, 150), FVector(10, 200, 150));
	Wall->Destroy();
	AI->GetCoverComponent()->BeginCoverHold(State, Held, Threat, nullptr);
	Destroyed->Destroy();
	TestFalse(TEXT("Destroyed cover with a moving threat is not delayed"), Hold(SideThreat));
	Wall = SpawnBox(FVector(70, 0, 150), FVector(10, 200, 150));

	// 엄폐·표적이 바뀌면(기존 초기화 경로) 이전 노출 시간·기준을 넘기지 않는다.
	AI->GetCoverComponent()->BeginCoverHold(AI->GetCoverComponent()->CombatCoverHold, Held, Threat, nullptr);
	AI->GetCoverComponent()->BeginCoverHold(AI->GetCoverComponent()->HitCoverHold, Held, Threat, nullptr);
	AI->GetCoverComponent()->CombatCoverHold.ExposedSince = 1.0f;
	AI->GetCoverComponent()->HitCoverHold.ExposedSince = 1.0f;
	AI->ResetCombatCover();
	AI->ResetHitCoverSearch();
	TestTrue(TEXT("Combat cover reset clears its hold state"), AI->GetCoverComponent()->CombatCoverHold.ExposedSince < 0.0f
		&& !AI->GetCoverComponent()->CombatCoverHold.HiddenThreatEye.IsSet() && AI->GetCoverComponent()->CombatCoverHold.Blockers.IsEmpty());
	TestTrue(TEXT("Hit cover reset clears its hold state"), AI->GetCoverComponent()->HitCoverHold.ExposedSince < 0.0f
		&& !AI->GetCoverComponent()->HitCoverHold.HiddenThreatEye.IsSet() && AI->GetCoverComponent()->HitCoverHold.Blockers.IsEmpty());
	// 기준 저장은 6점이 모두 가려질 때만 성공하고, 실패하면 불완전한 기준을 남기지 않는다.
	FPDAICoverHoldState Baseline;
	TestFalse(TEXT("Baseline fails when the cover is exposed"), AI->GetCoverComponent()->BeginCoverHold(Baseline, Held, SideThreat, nullptr));
	TestTrue(TEXT("Failed baseline leaves no partial state"), !Baseline.HiddenThreatEye.IsSet() && Baseline.Blockers.IsEmpty());

	// 확정: 후보 평가·확정 기준·유지 재검사가 같은 위협 위치(마지막 관측 눈 위치)를 쓴다.
	// 표적의 현재 위치와 마지막 관측 위치가 다를 때 평가와 확정이 엇갈리지 않는지 본다.
	ACharacter* ThreatActor = World->SpawnActor<ACharacter>(Spawn);
	if (!TestNotNull(TEXT("Threat character"), ThreatActor)) return false;
	ThreatActor->SetActorLocation(FVector(1000, 0, 90));
	AI->CurrentTarget = ThreatActor;
	AI->TargetSensing->RememberVisibleTarget(*ThreatActor);
	ThreatActor->SetActorLocation(FVector(0, 1000, 90));
	TestTrue(TEXT("Candidate evaluation uses the observed threat position, not the unobserved current one"),
		AI->GetCoverComponent()->IsHiddenFromCombatThreat(Hide, ThreatActor, EPDAICoverPosture::Standing));
	TestTrue(TEXT("Combat cover confirms at the same observed position"), AI->GetCoverComponent()->TryConfirmCover(Held, false));
	TestEqual(TEXT("Confirmed combat cover is Ready"), AI->GetCoverSearchStatus(), EPDAICoverSearchStatus::Ready);
	TestTrue(TEXT("Confirmed combat cover is reserved"), AI->GetCoverComponent()->CombatReservation.IsSet());
	TestTrue(TEXT("Confirmed combat cover stores the observed threat baseline"), AI->GetCoverComponent()->CombatCoverHold.HiddenThreatEye.IsSet()
		&& AI->GetCoverComponent()->CombatCoverHold.HiddenThreatEye.GetValue().Equals(AI->TargetSensing->GetLastSeenEyeLocation())
		&& !AI->GetCoverComponent()->CombatCoverHold.Blockers.IsEmpty());
	AI->ResetCombatCover();
	// 관측 위치에서 드러나는 자리는 현재 위치에서 가려져도 평가·확정 모두 실패하고 예약·Ready가 남지 않는다.
	AI->TargetSensing->RememberVisibleTarget(*ThreatActor);
	ThreatActor->SetActorLocation(FVector(1000, 0, 90));
	TestFalse(TEXT("Candidate exposed at the observed position is rejected"),
		AI->GetCoverComponent()->IsHiddenFromCombatThreat(Hide, ThreatActor, EPDAICoverPosture::Standing));
	TestFalse(TEXT("Combat cover is not confirmed when the baseline fails"), AI->GetCoverComponent()->TryConfirmCover(Held, false));
	TestTrue(TEXT("Failed confirmation does not publish Ready"), AI->GetCoverSearchStatus() != EPDAICoverSearchStatus::Ready);
	TestFalse(TEXT("Failed confirmation leaves no reservation"), AI->GetCoverComponent()->CombatReservation.IsSet());
	TestTrue(TEXT("Failed confirmation stores no baseline"), !AI->GetCoverComponent()->CombatCoverHold.HiddenThreatEye.IsSet() && AI->GetCoverComponent()->CombatCoverHold.Blockers.IsEmpty());
	// 피격 엄폐도 기록한 피격 위치로 같은 규칙을 따른다.
	AI->CurrentTarget = nullptr;
	AI->HitThreatEyeLocation = SideThreat;
	TestFalse(TEXT("Hit cover is not confirmed when exposed at the recorded threat"), AI->GetCoverComponent()->TryConfirmCover(Held, true));
	TestTrue(TEXT("Failed hit confirmation publishes nothing"), !AI->HasSelectedHitCover() && !AI->GetCoverComponent()->HitReservation.IsSet()
		&& AI->GetCoverComponent()->HitCoverSearchStatus != EPDAICoverSearchStatus::Ready);
	AI->HitThreatEyeLocation = Threat;
	TestTrue(TEXT("Hit cover confirms when hidden from the recorded threat"), AI->GetCoverComponent()->TryConfirmCover(Held, true));
	TestTrue(TEXT("Confirmed hit cover is Ready, reserved and has a baseline"), AI->GetCoverComponent()->HitCoverSearchStatus == EPDAICoverSearchStatus::Ready
		&& AI->GetCoverComponent()->HitReservation.IsSet() && AI->GetCoverComponent()->HitCoverHold.HiddenThreatEye.IsSet());
	AI->ResetHitCoverSearch();

	// 유예 0이면 기존처럼 첫 노출에서 바로 무효화한다.
	AI->CoverExposureGraceSeconds = 0.0f;
	State.Reset();
	TestFalse(TEXT("Zero grace invalidates immediately"), Hold(SideThreat));
	Wall->Destroy();
	return true;
}

#endif
