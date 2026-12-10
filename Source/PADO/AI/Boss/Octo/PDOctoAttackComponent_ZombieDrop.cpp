// UPDOctoAttackComponent 구현 중 천장 좀비 낙하(O3~O5):
// 돌 투척 내려찍는 순간 구역 안 낙하 지점(APDOctoZombieDropPoint)을 플레이어 가까운 쪽 우선 무작위로 골라 예고 FX를 띄우고,
// 예고 시간 뒤 지점 바로 아래에 좀비를 만들어 래그돌 낙하(UPDZombieThrownComponent::StartFall)로 떨어뜨린다.
// 수는 레이드 시작 인원별(DA), 동시 상한은 DA(0 = 없음). 떨어진 좀비는 가장 가까운 플레이어를 쫓는다(방해 역할).
#include "PDOctoAttackComponent.h"

#include "PDOcto.h"
#include "PDOctoConfigData.h"
#include "PDOctoZombieDropPoint.h"
#include "AI/Zombie/PDZombie.h"
#include "AI/Zombie/PDZombieController.h"
#include "AI/Zombie/Elite/PDZombieElite.h"
#include "AI/Zombie/Elite/PDZombieThrownComponent.h"
#include "Character/PDHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

namespace PDOctoZombieDropRules
{
	/** 같은 지점에 두 마리 이상이면 지점 둘레 이 반경에 나눠 놓는다. */
	constexpr float SharedPointSpacing = 120.0f;
	/** 홈 위치(착지할 바닥)를 지점 아래로 찾는 깊이. */
	constexpr float FloorSearchDepth = 5000.0f;
}

int32 UPDOctoAttackComponent::GetZombieDropCount() const
{
	const APDOcto* Octo = GetOcto();
	const TArray<int32>& Counts = GetConfig().ZombieDropCountByStartingPlayerCount;
	if (!Octo || Counts.IsEmpty()) return 0;
	// 레이드 시작 인원(1~4) 칸. 초기화 전(0명)·범위 밖은 가장 가까운 칸.
	const int32 Index = FMath::Clamp(Octo->GetStartingPlayerCount() - 1, 0, Counts.Num() - 1);
	return FMath::Max(Counts[Index], 0);
}

int32 UPDOctoAttackComponent::GetActiveDroppedZombieCount() const
{
	int32 Count = PendingZombieDrops.Num();
	for (const TWeakObjectPtr<APDZombie>& Zombie : DroppedZombies)
	{
		if (Zombie.IsValid() && Zombie->IsAlive()) ++Count;
	}
	return Count;
}

int32 UPDOctoAttackComponent::BeginZombieDrop()
{
	const APDOcto* Octo = GetOcto();
	UWorld* World = GetWorld();
	const UPDOctoConfigData& Config = GetConfig();
	if (!Octo || !World || !Octo->HasAuthority() || !Octo->IsAlive() || !Config.ZombieDropClass) return 0;
	// 앞선 예고가 아직 남아 있으면(시험 명령으로 연달아 부름) 그것부터 떨어뜨린다.
	FTimerManager& Timers = World->GetTimerManager();
	if (Timers.IsTimerActive(ZombieDropTimer))
	{
		Timers.ClearTimer(ZombieDropTimer);
		SpawnPendingDroppedZombies();
	}
	int32 Count = GetZombieDropCount();
	if (Config.ZombieDropAliveCap > 0)
	{
		Count = FMath::Min(Count, FMath::Max(Config.ZombieDropAliveCap - GetActiveDroppedZombieCount(), 0));
	}
	if (Count <= 0) return 0;
	TArray<APDOctoZombieDropPoint*> Points;
	ChooseZombieDropPoints(Count, Points);
	if (Points.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("Octo zombie drop: no APDOctoZombieDropPoint inside the arena."));
		return 0;
	}
	// 같은 지점은 예고를 한 번만 띄운다.
	TSet<const APDOctoZombieDropPoint*> Warned;
	for (APDOctoZombieDropPoint* Point : Points)
	{
		PendingZombieDrops.Add(Point);
		if (Warned.Contains(Point)) continue;
		Warned.Add(Point);
		Point->MulticastPlayWarning(Config.ZombieDropWarningFX.System, Config.ZombieDropWarningFX.Scale);
	}
	Timers.SetTimer(ZombieDropTimer, this, &ThisClass::SpawnPendingDroppedZombies, FMath::Max(Config.ZombieDropWarningSeconds, 0.01f), false);
	return Points.Num();
}

void UPDOctoAttackComponent::ClearZombieDrop(const bool bKillDropped)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ZombieDropTimer);
	PendingZombieDrops.Reset();
	if (!bKillDropped) return;
	TArray<TWeakObjectPtr<APDZombie>> Zombies = MoveTemp(DroppedZombies);
	DroppedZombies.Reset();
	for (const TWeakObjectPtr<APDZombie>& Weak : Zombies)
	{
		APDZombie* Zombie = Weak.Get();
		if (!Zombie || !Zombie->HasAuthority() || !Zombie->IsAlive()) continue;
		// 가해자 없는 사망: 마지막으로 때린 플레이어에게 처치가 올라가지 않는다.
		if (UPDHealthComponent* Health = Zombie->GetHealthComponent()) Health->Kill(nullptr, nullptr);
	}
}

void UPDOctoAttackComponent::ChooseZombieDropPoints(const int32 Count, TArray<APDOctoZombieDropPoint*>& OutPoints) const
{
	OutPoints.Reset();
	const APDOcto* Octo = GetOcto();
	if (!Octo || Count <= 0) return;
	// 구역 안 지점마다 가장 가까운 유효 플레이어까지 수평 거리(플레이어가 없으면 모두 같은 거리).
	TArray<TPair<float, APDOctoZombieDropPoint*>> Ranked;
	for (TActorIterator<APDOctoZombieDropPoint> It(GetWorld()); It; ++It)
	{
		if (!Octo->IsInsideArena(It->GetActorLocation())) continue;
		const AActor* Nearest = FindNearestEligiblePlayer(It->GetActorLocation());
		const float Distance = Nearest ? static_cast<float>(FVector::Dist2D(Nearest->GetActorLocation(), It->GetActorLocation())) : 0.0f;
		Ranked.Emplace(Distance, *It);
	}
	if (Ranked.IsEmpty()) return;
	Ranked.Sort([](const TPair<float, APDOctoZombieDropPoint*>& A, const TPair<float, APDOctoZombieDropPoint*>& B) { return A.Key < B.Key; });
	// 가까운 쪽(비율, 최소 떨어뜨릴 수만큼)만 후보로 남겨 섞는다.
	const int32 NearCount = FMath::CeilToInt(Ranked.Num() * GetConfig().ZombieDropNearPointRatio);
	const int32 PoolSize = FMath::Clamp(FMath::Max(NearCount, Count), 1, Ranked.Num());
	TArray<APDOctoZombieDropPoint*> Pool;
	for (int32 Index = 0; Index < PoolSize; ++Index) Pool.Add(Ranked[Index].Value);
	for (int32 Index = Pool.Num() - 1; Index > 0; --Index) Pool.Swap(Index, FMath::RandRange(0, Index));
	// 지점보다 많이 떨어뜨리면 같은 지점을 다시 쓴다(만들 때 둘레에 나눠 놓음).
	for (int32 Index = 0; Index < Count; ++Index) OutPoints.Add(Pool[Index % Pool.Num()]);
}

AActor* UPDOctoAttackComponent::FindNearestEligiblePlayer(const FVector& Location) const
{
	AActor* Nearest = nullptr;
	double Best = TNumericLimits<double>::Max();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Candidate = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Candidate || !IsEligibleTarget(Candidate)) continue;
		const double Distance = FVector::DistSquared2D(Candidate->GetActorLocation(), Location);
		if (Distance < Best)
		{
			Best = Distance;
			Nearest = Candidate;
		}
	}
	return Nearest;
}

void UPDOctoAttackComponent::SpawnPendingDroppedZombies()
{
	TArray<TWeakObjectPtr<APDOctoZombieDropPoint>> Drops = MoveTemp(PendingZombieDrops);
	PendingZombieDrops.Reset();
	const APDOcto* Octo = GetOcto();
	UWorld* World = GetWorld();
	if (!Octo || !World || !Octo->HasAuthority() || !Octo->IsAlive()) return;
	const UPDOctoConfigData& Config = GetConfig();
	DroppedZombies.RemoveAll([](const TWeakObjectPtr<APDZombie>& Zombie) { return !Zombie.IsValid() || !Zombie->IsAlive(); });
	TMap<const APDOctoZombieDropPoint*, int32> UsedCount;
	for (const TWeakObjectPtr<APDOctoZombieDropPoint>& Drop : Drops)
	{
		const APDOctoZombieDropPoint* Point = Drop.Get();
		if (!Point) continue;
		// 같은 지점 두 번째부터는 둘레에 나눠 놓는다(황금각으로 돌려 겹치지 않게).
		int32& Used = UsedCount.FindOrAdd(Point);
		const FVector Offset = Used > 0
			? FRotator(0.0f, 137.5f * Used, 0.0f).Vector() * PDOctoZombieDropRules::SharedPointSpacing
			: FVector::ZeroVector;
		++Used;
		const FVector Top = Point->GetDropLocation() + Offset;
		AActor* Target = FindNearestEligiblePlayer(Top);
		const float Yaw = Target
			? static_cast<float>((Target->GetActorLocation() - Top).Rotation().Yaw)
			: static_cast<float>(Point->GetActorRotation().Yaw);
		if (APDZombie* Zombie = SpawnFallingZombie(*World, Config.ZombieDropClass, Top, Yaw, Target,
			Config.ZombieDropGetUpAnimation, Config.ZombieDropGetUpPlayRate, Config.ZombieDropFlightAnimation, Config.ZombieDropHealthScale))
		{
			DroppedZombies.Add(Zombie);
		}
	}
}

APDZombie* UPDOctoAttackComponent::SpawnFallingZombie(UWorld& World, const TSubclassOf<APDZombie> ZombieClass, const FVector& TopLocation,
	const float Yaw, AActor* Target, UAnimSequence* GetUpAnimation, const float GetUpPlayRate, UAnimSequence* FlightAnimation, const float HealthScale)
{
	if (!ZombieClass) return nullptr;
	// 캡슐 위쪽이 TopLocation에 오게 만든다(천장에 박히지 않게).
	const APDZombie* Defaults = ZombieClass->GetDefaultObject<APDZombie>();
	const float HalfHeight = Defaults && Defaults->GetCapsuleComponent() ? Defaults->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.0f;
	// 체력 배율은 BeginPlay(최대 체력 채우기) 전에 정해야 해서 지연 스폰한다.
	const FTransform SpawnTransform(FRotator(0.0f, Yaw, 0.0f), TopLocation - FVector(0.0f, 0.0f, HalfHeight));
	APDZombie* Zombie = World.SpawnActorDeferred<APDZombie>(ZombieClass, SpawnTransform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Zombie) return nullptr;
	Zombie->SetSpawnHealthScale(HealthScale);
	Zombie->FinishSpawning(SpawnTransform);
	if (!IsValid(Zombie)) return nullptr;
	// 파견 좀비와 같이: 시야와 관계없이 표적을 쫓는 방해 역할. 홈은 떨어질 바닥(없으면 만든 자리).
	Zombie->SetZombieRole(EPDZombieRole::Disruptor);
	FHitResult Floor;
	FCollisionObjectQueryParams Floors;
	Floors.AddObjectTypesToQuery(ECC_WorldStatic);
	Floors.AddObjectTypesToQuery(ECC_WorldDynamic);
	const FVector Start = Zombie->GetActorLocation();
	const bool bFoundFloor = World.LineTraceSingleByObjectType(Floor, Start, Start - FVector(0.0f, 0.0f, PDOctoZombieDropRules::FloorSearchDepth),
		Floors, FCollisionQueryParams(SCENE_QUERY_STAT(PDOctoZombieDropFloor), false, Zombie));
	Zombie->SetHomeLocation(bFoundFloor ? Floor.ImpactPoint : Start);
	if (!Zombie->GetController()) Zombie->SpawnDefaultController();
	if (APDZombieController* AI = Cast<APDZombieController>(Zombie->GetController()))
	{
		if (Target) AI->AssignDispatchTarget(Target);
		AI->RefreshDecision();
	}
	UPDZombieThrownComponent* Fall = Zombie->FindComponentByClass<UPDZombieThrownComponent>();
	if (!Fall)
	{
		Fall = NewObject<UPDZombieThrownComponent>(Zombie);
		Zombie->AddInstanceComponent(Fall);
		Fall->RegisterComponent();
	}
	if (!Fall->StartFall(GetUpAnimation, GetUpPlayRate, FlightAnimation, Target))
	{
		UE_LOG(LogTemp, Warning, TEXT("Octo zombie drop: %s did not start falling."), *Zombie->GetName());
	}
	return Zombie;
}

#if !UE_BUILD_SHIPPING
namespace PDOctoDebug
{
	/**
	 * 호스트 머리 위 Height(cm)에서 낙하 좀비 Count마리를 떨어뜨린다(개발용, 좀비 낙하 기반 시험): PD.Octo.DropZombie [Height=1000] [Count=1].
	 * 좀비는 BP_PDZombie_Disruptor(호스트를 쫓음). 비행·일어서기 동작과 재생 속도는 BP_PDZombie_Elite 설정을 빌린다.
	 */
	void DropZombie(const TArray<FString>& Args, UWorld* World)
	{
		const float Height = Args.IsValidIndex(0) ? FMath::Max(100.0f, FCString::Atof(*Args[0])) : 1000.0f;
		const int32 Count = Args.IsValidIndex(1) ? FMath::Clamp(FCString::Atoi(*Args[1]), 1, 10) : 1;
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Body = Controller ? Controller->GetPawn() : nullptr;
		if (!Body || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogTemp, Warning, TEXT("PD.Octo.DropZombie: needs the host's own body in a game world."));
			return;
		}
		UClass* ZombieClass = LoadClass<APDZombie>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie_Disruptor.BP_PDZombie_Disruptor_C"));
		UClass* EliteClass = LoadClass<APDZombieElite>(nullptr, TEXT("/Game/PADO/AI/BluePrints/Zombie/Elite/BP_PDZombie_Elite.BP_PDZombie_Elite_C"));
		const APDZombieElite* Elite = EliteClass ? EliteClass->GetDefaultObject<APDZombieElite>() : nullptr;
		if (!ZombieClass || !Elite)
		{
			UE_LOG(LogTemp, Warning, TEXT("PD.Octo.DropZombie: BP_PDZombie_Disruptor or BP_PDZombie_Elite not found."));
			return;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			// 여러 마리면 머리 위 원 둘레에 나눠 놓는다.
			const FVector Offset = Count > 1 ? FRotator(0.0f, 360.0f * Index / Count, 0.0f).Vector() * 200.0f : FVector::ZeroVector;
			const APDZombie* Zombie = UPDOctoAttackComponent::SpawnFallingZombie(*World, ZombieClass,
				Body->GetActorLocation() + Offset + FVector(0.0f, 0.0f, Height), static_cast<float>(Body->GetActorRotation().Yaw), Body,
				Elite->GetThrownGetUpAnimation(), Elite->GetThrownGetUpPlayRate(), Elite->GetThrownFlightAnimation(),
				GetDefault<UPDOctoConfigData>()->ZombieDropHealthScale);
			UE_LOG(LogTemp, Display, TEXT("PD.Octo.DropZombie: %s at %.0f cm"), *GetNameSafe(Zombie), Height);
		}
	}

	/** 맵의 옥토가 지금 천장 좀비 낙하를 한 번 한다(개발용, 돌 투척 없이 낙하만 시험): PD.Octo.ZombieDrop */
	void ZombieDrop(const TArray<FString>& Args, UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogTemp, Warning, TEXT("PD.Octo.ZombieDrop: run it on the host."));
			return;
		}
		for (TActorIterator<APDOcto> It(World); It; ++It)
		{
			if (UPDOctoAttackComponent* Attack = It->GetAttack())
			{
				const int32 Count = Attack->BeginZombieDrop();
				UE_LOG(LogTemp, Display, TEXT("PD.Octo.ZombieDrop: %d zombies (active %d)"), Count, Attack->GetActiveDroppedZombieCount());
				return;
			}
		}
		UE_LOG(LogTemp, Warning, TEXT("PD.Octo.ZombieDrop: no Octo in this world."));
	}

	FAutoConsoleCommandWithWorldAndArgs DropZombieCommand(
		TEXT("PD.Octo.DropZombie"),
		TEXT("호스트 머리 위에서 낙하 좀비를 떨어뜨린다(개발용): PD.Octo.DropZombie [Height=1000] [Count=1]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DropZombie));
	FAutoConsoleCommandWithWorldAndArgs ZombieDropCommand(
		TEXT("PD.Octo.ZombieDrop"),
		TEXT("맵의 옥토가 지금 천장 좀비 낙하를 한 번 한다(개발용, DA 수·지점·예고 그대로): PD.Octo.ZombieDrop"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ZombieDrop));
}
#endif
