#include "PDRangedEnemySpawnManager.h"

#include "PDRangedEnemy.h"
#include "Character/PDHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

APDRangedEnemySpawnManager::APDRangedEnemySpawnManager()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void APDRangedEnemySpawnManager::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_Client) return;
	if (!EnemyClass || SpawnPoints.IsEmpty())
		UE_LOG(LogTemp, Warning, TEXT("%s: EnemyClass와 SpawnPoints를 지정해야 원거리 적을 보충합니다."), *GetName());
	ResolvedTargetAliveCount = TargetAliveCount;
	ResolvedMaxReplacements = MaxReplacements;
	APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	FGuid RaidId;
	int32 StartingPlayers = 0;
	if (Raid && !Raid->TryGetRaidStartInfo(RaidId, StartingPlayers))
	{
		Raid->OnRaidStarted().AddUObject(this, &ThisClass::HandleRaidStarted);
	}
	else
	{
		// 레이드 게임 상태가 없는 미리보기·검사 월드는 1인 기준이다.
		HandleRaidStarted(RaidId, Raid ? StartingPlayers : 1);
	}
	GetWorldTimerManager().SetTimer(CheckTimer, this, &ThisClass::CheckPopulation,
		FMath::Max(0.1f, CheckInterval), true);
}

void APDRangedEnemySpawnManager::HandleRaidStarted(const FGuid& RaidId, int32 StartingPlayers)
{
	const auto ByPlayers = [StartingPlayers](const TArray<int32>& Values, int32 Fallback)
	{
		return Values.IsValidIndex(StartingPlayers - 1) ? FMath::Max(0, Values[StartingPlayers - 1]) : Fallback;
	};
	ResolvedTargetAliveCount = ByPlayers(TargetAliveCountByPlayers, TargetAliveCount);
	ResolvedMaxReplacements = ByPlayers(MaxReplacementsByPlayers, MaxReplacements);
	bPopulationStarted = true;
}

void APDRangedEnemySpawnManager::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(CheckTimer);
	if (APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr)
	{
		Raid->OnRaidStarted().RemoveAll(this);
	}
	// 이미 나온 적·시체는 지우지 않는다. 월드 종료는 엔진이 처리한다.
	Super::EndPlay(Reason);
}

void APDRangedEnemySpawnManager::CheckPopulation()
{
	if (!bPopulationStarted) return;
	const double Now = GetWorld()->GetTimeSeconds();
	if (!bEnemiesCollected)
	{
		// 시작 인원 조건에 맞지 않아 사라지는 배치 적은 이미 파괴 중이므로 세지 않는다.
		for (TActorIterator<APDRangedEnemy> It(GetWorld()); It; ++It)
		{
			if (!It->IsActorBeingDestroyed() && !It->GetHealthComponent()->IsDead()) Enemies.Add(*It);
		}
		InitialSpawnsRemaining = FMath::Max(0, ResolvedTargetAliveCount - Enemies.Num());
		bEnemiesCollected = true;
	}
	// 사망 확정만 빈자리로 센다. 기절 중인 적과 시체를 혼동하지 않고, 죽지 않고 사라진 적은 보충하지 않는다.
	int32 Deaths = 0;
	Enemies.RemoveAll([&Deaths](const TWeakObjectPtr<APDRangedEnemy>& Enemy)
	{
		if (!Enemy.IsValid()) return true;
		if (Enemy->GetHealthComponent()->IsDead()) { ++Deaths; return true; }
		return Enemy->IsActorBeingDestroyed();
	});
	for (int32 Index = 0; Index < Deaths; ++Index) ReplacementTimes.Add(Now + RespawnDelay);
	if (!bSpawningEnabled || !EnemyClass || Enemies.Num() >= ResolvedTargetAliveCount) return;
	const bool bInitialSpawn = InitialSpawnsRemaining > 0;
	if (!bInitialSpawn && (ReplacementCount >= ResolvedMaxReplacements || ReplacementTimes.IsEmpty()
		|| Now < ReplacementTimes[0])) return;

	const APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	if (Raid)
	{
		FGuid RaidId;
		int32 StartingPlayers = 0;
		if (!Raid->TryGetRaidStartInfo(RaidId, StartingPlayers) || !Raid->HasMatchStarted()
			|| Raid->HasMatchEnded() || Raid->IsRaidClosing() || Raid->IsRaidStartPending()) return;
	}
	TArray<APawn*> Players;
	TArray<FVector> Views;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC) continue;
		FVector View;
		FRotator Rotation;
		PC->GetPlayerViewPoint(View, Rotation);
		Views.Add(View); // 관전자의 시점도 노출 검사에 포함한다.
		APDCharacterBase* Player = Cast<APDCharacterBase>(PC->GetPawn());
		if (!Player || Player->GetHealthComponent()->IsDead()
			|| (Raid && Raid->IsPlayerExiting(PC->PlayerState))) continue;
		Players.Add(Player);
		Player->GetActorEyesViewPoint(View, Rotation);
		Views.Add(View); // 원격 카메라 위치와 별개로 서버의 몸 시점에서도 가려져야 한다.
	}
	if (Players.IsEmpty()) return;
	FTransform Transform;
	ATargetPoint* Point = nullptr;
	if (!FindSpawnTransform(Players, Views, Transform, Point)) return;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
	APDRangedEnemy* Enemy = GetWorld()->SpawnActor<APDRangedEnemy>(EnemyClass, Transform, Params);
	if (!Enemy) return;
	if (!Enemy->GetController()) Enemy->SpawnDefaultController();
	Enemies.Add(Enemy);
	PointReadyTimes.Add(Point, Now + PointReuseDelay);
	if (bInitialSpawn) --InitialSpawnsRemaining;
	else
	{
		++ReplacementCount;
		ReplacementTimes.RemoveAt(0);
	}
}

bool APDRangedEnemySpawnManager::FindSpawnTransform(const TArray<APawn*>& Players,
	const TArray<FVector>& Views, FTransform& OutTransform, ATargetPoint*& OutPoint) const
{
	const UNavigationSystemV1* Nav = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!Nav) return false;
	const APDRangedEnemy* Defaults = EnemyClass.GetDefaultObject();
	const UCapsuleComponent* Capsule = Defaults->GetCapsuleComponent();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	FCollisionQueryParams Query(SCENE_QUERY_STAT(PDRangedSpawn), false, this);
	// 캐릭터나 손에 든 무기는 스폰을 감춰 주는 고정 엄폐물로 인정하지 않는다.
	auto IgnoreCharacter = [&Query](AActor* Actor)
	{
		Query.AddIgnoredActor(Actor);
		TArray<AActor*> Attached;
		Actor->GetAttachedActors(Attached, true, true);
		Query.AddIgnoredActors(Attached);
	};
	for (APawn* Player : Players) IgnoreCharacter(Player);
	for (const auto& Enemy : Enemies) if (Enemy.IsValid()) IgnoreCharacter(Enemy.Get());
	TArray<ATargetPoint*> Candidates;
	for (ATargetPoint* Point : SpawnPoints)
	{
		if (IsValid(Point) && GetWorld()->GetTimeSeconds() >= PointReadyTimes.FindRef(Point)) Candidates.AddUnique(Point);
	}
	// 무작위로 하나씩 꺼내므로 같은 후보를 반복 검사하지 않는다.
	while (!Candidates.IsEmpty())
	{
		const int32 Index = FMath::RandHelper(Candidates.Num());
		ATargetPoint* Point = Candidates[Index];
		Candidates.RemoveAtSwap(Index);
		FNavLocation Floor;
		if (!Nav->ProjectPointToNavigation(Point->GetActorLocation(), Floor, FVector(100, 100, 200))) continue;
		const FVector Center = Floor.Location + FVector::UpVector * (HalfHeight + 2.0f);
		bool bSafe = true;
		for (APawn* Player : Players)
		{
			if (FVector::DistSquared(Center, Player->GetActorLocation()) < FMath::Square(MinPlayerDistance))
			{ bSafe = false; break; }
		}
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
		if (!bSafe || GetWorld()->OverlapBlockingTestByProfile(Center, FQuat::Identity, Capsule->GetCollisionProfileName(), Shape)
			|| GetWorld()->OverlapAnyTestByObjectType(Center, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), Shape)) continue;
		// 몸통·머리 중 하나라도 어느 시점에서든 드러나면 보충하지 않는다. 시야각은 제한하지 않는다.
		for (const FVector& View : Views)
		{
			if (!GetWorld()->LineTraceTestByChannel(View, Center, ECC_Visibility, Query)
				|| !GetWorld()->LineTraceTestByChannel(View, Center + FVector::UpVector * (HalfHeight * 0.8f), ECC_Visibility, Query))
			{ bSafe = false; break; }
		}
		if (!bSafe) continue;
		// 고립된 NavMesh 조각에 생성되지 않도록 최소 한 플레이어 쪽으로 완전한 경로가 있어야 한다.
		bool bReachable = false;
		for (APawn* Player : Players)
		{
			const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Floor.Location,
				Player->GetNavAgentLocation());
			if (Path && Path->IsValid() && !Path->IsPartial()) { bReachable = true; break; }
		}
		if (!bReachable) continue;
		OutPoint = Point;
		OutTransform = FTransform(FRotator(0, Point->GetActorRotation().Yaw, 0), Center);
		return true;
	}
	return false;
}
