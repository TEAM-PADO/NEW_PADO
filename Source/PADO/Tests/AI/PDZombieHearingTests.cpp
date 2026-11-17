#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AI/Noise/PDNoiseMessage.h"
#include "AI/Zombie/Hearing/PDZombieHearingSubsystem.h"
#include "AI/Zombie/PDZombie.h"
#include "AI/Zombie/PDZombieController.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Perception/AISense_Hearing.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"

namespace PDZombieHearingTests
{
	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	/** 좀비 AI가 빙의한 좀비(+X를 봄). StateTree 없이 판단 정보만 쓴다. */
	APDZombieController* SpawnZombieAI(UWorld& World, const FVector& Location)
	{
		const FTransform Transform(FRotator::ZeroRotator, Location);
		APDZombie* Zombie = World.SpawnActorDeferred<APDZombie>(APDZombie::StaticClass(), Transform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Zombie) return nullptr;
		Zombie->AutoPossessAI = EAutoPossessAI::Disabled;
		Zombie->FinishSpawning(Transform);
		Zombie->DispatchBeginPlay();
		APDZombieController* AI = World.SpawnActor<APDZombieController>();
		if (AI) AI->Possess(Zombie);
		return AI;
	}

	ATPSCharacterBase* SpawnPlayer(UWorld& World, const FVector& Location)
	{
		APlayerController* Controller = World.SpawnActor<APlayerController>();
		ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(&World, Location);
		if (!Controller || !Body || !Body->GetPlayerState()) return nullptr;
		Controller->PlayerState = Body->GetPlayerState();
		Controller->PlayerState->SetOwner(Controller);
		Controller->Possess(Body);
		Controller->SetControlRotation(FRotator::ZeroRotator);
		return Body;
	}

	FPDNoiseMessage MakeNoise(const FVector& Location, AActor* Instigator, const TCHAR* Tag)
	{
		FPDNoiseMessage Message;
		Message.Location = Location;
		Message.Instigator = Instigator;
		Message.NoiseTag = Tag;
		return Message;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDZombieHearingTest,
	"PADO.AI.Zombie.Hearing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDZombieHearingTest::RunTest(const FString& Parameters)
{
	using namespace PDZombieHearingTests;
	using PDZombieHearingRules::ENoiseKind;
	TestTrue(TEXT("총성 분류"), PDZombieHearingRules::Classify(TEXT("Gunshot")) == ENoiseKind::Gunshot);
	TestTrue(TEXT("폭발 분류"), PDZombieHearingRules::Classify(TEXT("Explosion")) == ENoiseKind::Explosion);
	TestTrue(TEXT("다른 소리는 엔진 청각"), PDZombieHearingRules::Classify(TEXT("EnemyShot")) == ENoiseKind::None);
	TestTrue(TEXT("플레이어 달리기 소리는 좀비 발소리 규칙"), PDZombieHearingRules::Classify(TEXT("Run")) == ENoiseKind::Footstep);

	// 발소리 종류: 앉기 > 질주 > 천천히 걷기(요청 또는 걷기 속도 이하) > 달리기. 공중이거나 거의 멈췄으면 없음.
	using PDZombieHearingRules::EFootstep;
	using PDZombieHearingRules::ClassifyFootstep;
	TestTrue(TEXT("공중이면 발소리 없음"), ClassifyFootstep(false, 400.0f, false, false, false, 180.0f) == EFootstep::None);
	TestTrue(TEXT("멈추면 발소리 없음"), ClassifyFootstep(true, 5.0f, false, false, false, 180.0f) == EFootstep::None);
	TestTrue(TEXT("앉아서 이동"), ClassifyFootstep(true, 150.0f, true, false, true, 180.0f) == EFootstep::Crouch);
	TestTrue(TEXT("질주"), ClassifyFootstep(true, 500.0f, false, false, true, 180.0f) == EFootstep::Sprint);
	TestTrue(TEXT("천천히 걷기 요청"), ClassifyFootstep(true, 300.0f, false, true, false, 180.0f) == EFootstep::Walk);
	TestTrue(TEXT("걷기 속도 이하"), ClassifyFootstep(true, 170.0f, false, false, false, 180.0f) == EFootstep::Walk);
	TestTrue(TEXT("기본 달리기"), ClassifyFootstep(true, 350.0f, false, false, false, 180.0f) == EFootstep::Run);
	const APDZombie* Defaults = GetDefault<APDZombie>();
	TestEqual(TEXT("총성 청각 기본 35m"), Defaults->GetGunshotHearingRange(), 3500.0f);
	TestEqual(TEXT("폭발 청각 기본 50m"), Defaults->GetExplosionHearingRange(), 5000.0f);
	TestEqual(TEXT("근처 탄 기본 3m"), Defaults->GetNearMissRange(), 300.0f);

	FWorldScope Scope;
	if (!TestNotNull(TEXT("테스트 World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	UPDZombieHearingSubsystem* Hearing = World.GetSubsystem<UPDZombieHearingSubsystem>();
	// 플레이어는 원점에서 +X를 조준한다. 좀비는 모두 시야 거리(15m) 밖이라 시야로 표적을 잡지 않는다.
	ATPSCharacterBase* Player = SpawnPlayer(World, FVector(0.0f, 0.0f, 100.0f));
	APDZombieController* Near = SpawnZombieAI(World, FVector(0.0f, 2000.0f, 100.0f));      // 옆 20m
	APDZombieController* Mid = SpawnZombieAI(World, FVector(0.0f, -4000.0f, 100.0f));      // 옆 40m
	APDZombieController* Far = SpawnZombieAI(World, FVector(0.0f, -6000.0f, 100.0f));      // 옆 60m
	APDZombieController* OnLine = SpawnZombieAI(World, FVector(5000.0f, 200.0f, 100.0f));  // 조준선 2m 옆, 50m 앞
	APDZombieController* OffLine = SpawnZombieAI(World, FVector(5000.0f, 600.0f, 100.0f)); // 조준선 6m 옆, 50m 앞
	if (!TestNotNull(TEXT("청각 서브시스템"), Hearing) || !TestNotNull(TEXT("플레이어"), Player) || !TestNotNull(TEXT("좀비 20m"), Near) ||
		!TestNotNull(TEXT("좀비 40m"), Mid) || !TestNotNull(TEXT("좀비 60m"), Far) || !TestNotNull(TEXT("조준선 좀비"), OnLine) ||
		!TestNotNull(TEXT("조준선 밖 좀비"), OffLine))
	{
		return false;
	}

	// 적대가 아닌 발생자(좀비·적 AI)의 총성은 듣지 않는다.
	APawn* NotHostile = Cast<APawn>(Near->GetPawn());
	Hearing->ReceiveNoise(MakeNoise(FVector(0.0f, 1900.0f, 100.0f), NotHostile, TEXT("Gunshot")));
	TestFalse(TEXT("적대가 아닌 발생자의 총성은 무시"), Near->HasNoise() || Near->DamageClue.IsSet());

	// 총성: 35m 안만 듣고, 조준선 3m 안은 맞은 것처럼 쏜 쪽을 경계한다.
	const FVector Muzzle(50.0f, 0.0f, 150.0f);
	Hearing->ReceiveNoise(MakeNoise(Muzzle, Player, TEXT("Gunshot")));
	TestTrue(TEXT("20m 총성은 들음"), Near->HasNoise());
	TestTrue(TEXT("총성 위치를 조사"), Near->GetNoiseLocation().Equals(Muzzle, 1.0f));
	TestFalse(TEXT("40m 총성은 못 들음"), Mid->HasNoise());
	TestFalse(TEXT("50m 앞 조준선 좀비도 총성은 못 들음"), OnLine->HasNoise());
	TestTrue(TEXT("조준선 2m 옆 좀비는 쏜 쪽을 경계"), OnLine->DamageClue.IsSet() &&
		OnLine->DamageClue.GetValue().Equals(Player->GetActorLocation(), 1.0f));
	TestFalse(TEXT("조준선 6m 옆 좀비는 반응 없음"), OffLine->DamageClue.IsSet() || OffLine->HasNoise());
	TestFalse(TEXT("조준선과 먼 좀비는 근처 탄 반응 없음"), Near->DamageClue.IsSet());

	// 폭발: 50m 안만 듣는다. 근처 탄 판정은 하지 않는다.
	Hearing->ReceiveNoise(MakeNoise(FVector(0.0f, 0.0f, 100.0f), Player, TEXT("Explosion")));
	TestTrue(TEXT("40m 폭발은 들음"), Mid->HasNoise());
	TestFalse(TEXT("60m 폭발은 못 들음"), Far->HasNoise());
	TestFalse(TEXT("폭발은 근처 탄 판정 없음"), OffLine->DamageClue.IsSet());

	// 엔진 청각으로 들어온 총성은 무시하고(무기 데이터의 10m를 따르지 않음), 다른 소리는 그대로 듣는다.
	const UAISense_Hearing& HearingSense = *GetDefault<UAISense_Hearing>();
	Far->OnTargetPerceptionUpdated(Player, FAIStimulus(HearingSense, 1.0f, FVector(0.0f, -5900.0f, 100.0f),
		Far->GetPawn()->GetActorLocation(), FAIStimulus::SensingSucceeded, TEXT("Gunshot")));
	TestFalse(TEXT("엔진 청각 총성은 무시"), Far->HasNoise());
	Far->OnTargetPerceptionUpdated(Player, FAIStimulus(HearingSense, 1.0f, FVector(0.0f, -5900.0f, 100.0f),
		Far->GetPawn()->GetActorLocation(), FAIStimulus::SensingSucceeded, TEXT("Run")));
	TestFalse(TEXT("엔진 청각 달리기 소리(3m)는 무시"), Far->HasNoise());
	Far->OnTargetPerceptionUpdated(Player, FAIStimulus(HearingSense, 1.0f, FVector(0.0f, -5900.0f, 100.0f),
		Far->GetPawn()->GetActorLocation(), FAIStimulus::SensingSucceeded, TEXT("Door")));
	TestTrue(TEXT("엔진 청각 다른 소리는 들음"), Far->HasNoise());

	TestEqual(TEXT("질주 발소리 기본 10m"), Defaults->GetSprintFootstepHearingRange(), 1000.0f);
	TestEqual(TEXT("달리기 발소리 기본 5m"), Defaults->GetRunFootstepHearingRange(), 500.0f);
	TestEqual(TEXT("발소리 다시 듣기 대기 기본 3초"), Defaults->GetFootstepRehearSeconds(), 3.0f);
	TestEqual(TEXT("벽 너머 발소리 배율 기본 0.5"), Defaults->GetFootstepOccludedRangeScale(), 0.5f);

	// 발소리 거리(기본): 질주 10m · 달리기 5m · 천천히 걷기 2m · 앉기 0. 새 자리에서 새 좀비로 확인한다.
	const FVector Spot(0.0f, 9000.0f, 100.0f);
	Player->SetActorLocation(Spot);
	APDZombieController* Close = SpawnZombieAI(World, Spot + FVector(150.0f, -100.0f, 0.0f)); // 1.8m
	APDZombieController* Mid4 = SpawnZombieAI(World, Spot + FVector(400.0f, -150.0f, 0.0f)); // 4.3m
	APDZombieController* Mid8 = SpawnZombieAI(World, Spot + FVector(800.0f, -300.0f, 0.0f)); // 8.5m
	APDZombieController* Far11 = SpawnZombieAI(World, Spot + FVector(1100.0f, 0.0f, 0.0f));  // 11m
	if (!TestNotNull(TEXT("발소리 좀비"), Close) || !Mid4 || !Mid8 || !Far11) return false;
	auto HeardAt = [](const APDZombieController* AI, const FVector& At) { return AI->HasNoise() && AI->GetNoiseLocation().Equals(At, 1.0f); };
	Hearing->HandleFootstep(*Player, EFootstep::Crouch);
	TestFalse(TEXT("앉아서 움직이면 아무도 못 들음"), HeardAt(Close, Spot) || HeardAt(Mid4, Spot));
	Hearing->HandleFootstep(*Player, EFootstep::Walk);
	TestTrue(TEXT("천천히 걸으면 2m 안만 들음"), HeardAt(Close, Spot) && !HeardAt(Mid4, Spot));
	Hearing->HandleFootstep(*Player, EFootstep::Run);
	TestTrue(TEXT("달리면 5m 안까지 들음"), HeardAt(Mid4, Spot) && !HeardAt(Mid8, Spot));
	Hearing->HandleFootstep(*Player, EFootstep::Sprint);
	TestTrue(TEXT("질주하면 10m 안까지 들음"), HeardAt(Mid8, Spot) && !HeardAt(Far11, Spot));

	// 다시 듣기 대기: 한 번 들은 좀비는 대기 동안 새 위치를 받지 않고, 대기가 끝나면 새 위치를 조사한다.
	const FVector Moved = Spot + FVector(0.0f, 300.0f, 0.0f);
	Player->SetActorLocation(Moved);
	Hearing->HandleFootstep(*Player, EFootstep::Sprint);
	TestTrue(TEXT("대기 중이면 옛 발소리 위치 유지"), HeardAt(Close, Spot) && !Close->CanHearFootstep());
	TestTrue(TEXT("대기 끝은 들은 시각 + 3초"), FMath::IsNearlyEqual(Close->FootstepRestUntil, World.GetTimeSeconds() + 3.0f));
	Close->FootstepRestUntil = World.GetTimeSeconds();
	Hearing->HandleFootstep(*Player, EFootstep::Sprint);
	TestTrue(TEXT("대기가 끝나면 새 발소리 위치를 조사"), HeardAt(Close, Moved));

	// 벽 너머: 달리기 5m × 0.5 = 2.5m 안만 듣는다. 벽은 플레이어 +X 1m(두께 20cm, 폭·높이 4m).
	const FVector WallSpot(0.0f, 20000.0f, 100.0f);
	Player->SetActorLocation(WallSpot);
	AStaticMeshActor* Wall = World.SpawnActor<AStaticMeshActor>(WallSpot + FVector(100.0f, 0.0f, 0.0f), FRotator::ZeroRotator);
	APDZombieController* WallNear = SpawnZombieAI(World, WallSpot + FVector(200.0f, 0.0f, 0.0f));  // 벽 뒤 2m
	APDZombieController* WallFar = SpawnZombieAI(World, WallSpot + FVector(400.0f, 0.0f, 0.0f));   // 벽 뒤 4m
	APDZombieController* OpenFar = SpawnZombieAI(World, WallSpot + FVector(-400.0f, 0.0f, 0.0f));  // 트인 4m
	if (!TestNotNull(TEXT("벽"), Wall) || !TestNotNull(TEXT("벽 뒤 좀비"), WallNear) || !WallFar || !OpenFar) return false;
	Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Wall->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Wall->GetStaticMeshComponent()->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Wall->SetActorScale3D(FVector(0.2f, 4.0f, 4.0f));
	TestTrue(TEXT("벽이 좀비와 플레이어 사이를 막음"), Hearing->IsFootstepBlocked(*WallFar->GetPawn(), *Player));
	TestFalse(TEXT("트인 쪽은 막지 않음"), Hearing->IsFootstepBlocked(*OpenFar->GetPawn(), *Player));
	Hearing->HandleFootstep(*Player, EFootstep::Run);
	TestTrue(TEXT("벽 뒤 2m는 들음"), HeardAt(WallNear, WallSpot));
	TestFalse(TEXT("벽 뒤 4m는 못 들음"), HeardAt(WallFar, WallSpot));
	TestTrue(TEXT("트인 4m는 들음"), HeardAt(OpenFar, WallSpot));
	return true;
}

#endif
