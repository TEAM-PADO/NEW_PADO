#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AI/Components/PDAITargetSensingComponent.h"
#include "AI/Noise/PDNoiseMessage.h"
#include "AI/Zombie/Hearing/PDZombieHearingSubsystem.h"
#include "AI/Zombie/PDZombie.h"
#include "AI/Zombie/PDZombieController.h"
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
	TestTrue(TEXT("엔진 청각 다른 소리는 들음"), Far->HasNoise());
	return true;
}

#endif
