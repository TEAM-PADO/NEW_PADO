#include "PDZombieNoiseSubsystem.h"

#include "PADO/AI/Zombie/PDZombieBalanceData.h"
#include "PDZombieNoiseZone.h"
#include "PDZombieSpawnPoint.h"
#include "PADO/AI/Noise/PDNoiseMessage.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/AI/Zombie/PDZombieController.h"
#include "PADO/Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieNoise, Log, All);

namespace PDZombieNoiseRules
{
	int32 GetPoints(const FName NoiseTag)
	{
		static const FName Gunshot(TEXT("Gunshot"));
		static const FName Explosion(TEXT("Explosion"));
		if (NoiseTag == Gunshot) return UPDZombieBalanceData::Get().GunshotPoints;
		if (NoiseTag == Explosion) return UPDZombieBalanceData::Get().ExplosionPoints;
		return 0;
	}

	int32 GetRaidBudget(const int32 StartingPlayerCount)
	{
		return UPDZombieBalanceData::Get().RaidSpawnBudget.Get(StartingPlayerCount);
	}

	FVector GetSlotLocation(const FVector& PointLocation, const FVector& PointRight, const int32 Slot)
	{
		const int32 Step = (Slot + 1) / 2;
		const float Side = Slot % 2 == 1 ? 1.0f : -1.0f;
		return PointLocation + PointRight * (Side * Step * SpawnSlotSpacing);
	}

	bool IsInView(const FVector& Eye, const FRotator& ViewRotation, const FVector& Point)
	{
		// 위아래를 보는 것과 관계없이 수평 방향만 본다(내려다봐도 앞쪽 포인트는 보이는 것으로).
		const FVector Forward = ViewRotation.Vector().GetSafeNormal2D();
		const FVector ToPoint = (Point - Eye).GetSafeNormal2D();
		if (Forward.IsNearlyZero() || ToPoint.IsNearlyZero()) return true;
		return FVector::DotProduct(Forward, ToPoint) >= FMath::Cos(FMath::DegreesToRadians(UPDZombieBalanceData::Get().SpawnViewHalfAngleDegrees));
	}
}

UPDZombieNoiseSubsystem* UPDZombieNoiseSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UPDZombieNoiseSubsystem>() : nullptr;
}

bool UPDZombieNoiseSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UPDZombieNoiseSubsystem::HasServerAuthority() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

void UPDZombieNoiseSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!HasServerAuthority()) return;
	if (UGameplayMessageSubsystem::HasInstance(&InWorld))
	{
		NoiseListener = UGameplayMessageSubsystem::Get(&InWorld).RegisterListener(
			TAG_PD_Message_AI_Noise, this, &ThisClass::HandleNoiseMessage);
	}
	// 레이드 동안 밸런스 에셋이 메모리에서 내려가지 않게 잡아 둔다.
	Balance = &UPDZombieBalanceData::Get();
	InWorld.GetTimerManager().SetTimer(DecayTimer, FTimerDelegate::CreateUObject(this, &ThisClass::DecayScores),
		UPDZombieBalanceData::Get().ScoreDecayInterval, true);
}

void UPDZombieNoiseSubsystem::Deinitialize()
{
	if (NoiseListener.IsValid()) NoiseListener.Unregister();
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DecayTimer);
	Super::Deinitialize();
}

void UPDZombieNoiseSubsystem::RegisterZone(APDZombieNoiseZone& Zone)
{
	Zones.FindOrAdd(&Zone);
	if (!HasServerAuthority()) return;
	// 성능: 생성 포인트의 좀비 클래스를 레이드 시작(구역 등록) 때 비동기로 미리 불러 둔다. 첫 소음 생성에서 BP를 동기로 불러오며 멈칫하지 않게 한다.
	for (APDZombieSpawnPoint* Point : Zone.GetSpawnPoints())
	{
		if (IsValid(Point)) Point->PreloadZombieClass();
	}
}

void UPDZombieNoiseSubsystem::UnregisterZone(APDZombieNoiseZone& Zone)
{
	Zones.Remove(&Zone);
}

void UPDZombieNoiseSubsystem::HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message)
{
	ReceiveNoise(Message);
}

void UPDZombieNoiseSubsystem::ReceiveNoise(const FPDNoiseMessage& Message)
{
	if (!HasServerAuthority()) return;
	const int32 Points = PDZombieNoiseRules::GetPoints(Message.NoiseTag);
	const APawn* Source = Cast<APawn>(Message.Instigator);
	// 플레이어가 낸 총성·폭발만 센다. 적의 총성 같은 다른 소음은 좀비 청각 반응에만 쓰인다.
	if (Points <= 0 || !Source || !Source->IsPlayerControlled()) return;
	APDZombieNoiseZone* Zone = FindZone(Message.Location);
	if (!Zone || !RefreshRaidBudget()) return;
	FZoneState& State = Zones.FindOrAdd(Zone);
	State.Score = FMath::Min(UPDZombieBalanceData::Get().SpawnScore, State.Score + Points);
	UE_LOG(LogPDZombieNoise, Verbose, TEXT("%s: %s +%d -> %d/%d"), *Zone->GetName(), *Message.NoiseTag.ToString(),
		Points, State.Score, UPDZombieBalanceData::Get().SpawnScore);
	if (State.Score < UPDZombieBalanceData::Get().SpawnScore) return;
	const float Now = GetWorld()->GetTimeSeconds();
	FString Blocked;
	if (Now < State.ReuseTime)
	{
		Blocked = FString::Printf(TEXT("zone reuse wait %.0fs"), State.ReuseTime - Now);
	}
	else if (Now >= State.NextSpawnCheckTime)
	{
		State.NextSpawnCheckTime = Now + 0.25f;
		if (TrySpawn(*Zone, Message.Location, Message.NoiseTag, Blocked) > 0)
		{
			State.Score = 0;
			State.ReuseTime = Now + UPDZombieBalanceData::Get().ZoneReuseSeconds;
			State.NextBlockedLogTime = 0.0f;
			return;
		}
		// 성능: 막혔으면(보이는 포인트·길 없음 등) 구역 설정 시간 동안 다시 시도하지 않는다. 시도마다 포인트·옆자리별 길 찾기를 바로 한다.
		State.NextSpawnCheckTime = Now + FMath::Max(0.25f, Zone->GetBlockedSpawnRetrySeconds());
	}
	// 조건(재사용 대기·예산·유효 포인트)이 부족하면 점수를 그대로 두고, 2초마다 줄어드는 규칙만 계속된다.
	// 사격마다 남기지 않고 감소 간격마다 한 번 이유를 남긴다.
	if (!Blocked.IsEmpty() && Now >= State.NextBlockedLogTime)
	{
		State.NextBlockedLogTime = Now + UPDZombieBalanceData::Get().ScoreDecayInterval;
		UE_LOG(LogPDZombieNoise, Log, TEXT("%s: score %d but not spawning (%s)"), *Zone->GetName(), State.Score, *Blocked);
	}
}

void UPDZombieNoiseSubsystem::DecayScores()
{
	for (auto It = Zones.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
			continue;
		}
		It.Value().Score = FMath::Max(0, It.Value().Score - 1);
	}
}

int32 UPDZombieNoiseSubsystem::GetZoneScore(const APDZombieNoiseZone& Zone) const
{
	const FZoneState* State = Zones.Find(&Zone);
	return State ? State->Score : 0;
}

int32 UPDZombieNoiseSubsystem::GetRemainingBudget()
{
	return RefreshRaidBudget() ? RemainingBudget : 0;
}

bool UPDZombieNoiseSubsystem::RefreshRaidBudget()
{
	if (!HasServerAuthority()) return false;
	const APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	if (!Raid)
	{
		// 레이드 게임모드가 없는 시험 맵은 현재 인원을 사용한다.
		if (RemainingBudget == INDEX_NONE)
		{
			RemainingBudget = PDZombieNoiseRules::GetRaidBudget(GetWorld()->GetNumPlayerControllers());
		}
		return true;
	}
	FGuid RaidId;
	int32 Players = 0;
	if (Raid->IsRaidClosing() || !Raid->TryGetRaidStartInfo(RaidId, Players)) return false;
	if (BudgetRaidId != RaidId)
	{
		BudgetRaidId = RaidId;
		RemainingBudget = PDZombieNoiseRules::GetRaidBudget(Players);
		SpawnedCount = 0;
		for (auto& Entry : Zones) Entry.Value = FZoneState();
	}
	return true;
}

APDZombieNoiseZone* UPDZombieNoiseSubsystem::FindZone(const FVector& Location) const
{
	// 소음은 한 구역에만 기록한다. 겹친 구역이면 가장 작은 구역이다.
	APDZombieNoiseZone* Best = nullptr;
	for (const TPair<TWeakObjectPtr<APDZombieNoiseZone>, FZoneState>& Entry : Zones)
	{
		APDZombieNoiseZone* Zone = Entry.Key.Get();
		if (Zone && Zone->ContainsPoint(Location) && (!Best || Zone->GetVolume() < Best->GetVolume())) Best = Zone;
	}
	return Best;
}

bool UPDZombieNoiseSubsystem::IsSpawnPointUsable(const APDZombieSpawnPoint& Point, const FVector& PointLocation, const FVector& NoiseLocation,
	FString* OutReason) const
{
	UWorld* World = GetWorld();
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Player) continue;
		const float Distance = FVector::Dist(Player->GetActorLocation(), PointLocation);
		if (Distance > UPDZombieBalanceData::Get().SpawnVisibleDistance) continue;
		if (Distance <= UPDZombieBalanceData::Get().SpawnNearBlockDistance)
		{
			if (OutReason)
			{
				*OutReason = FString::Printf(TEXT("%s too close to %s (%.0fm)"), *Point.GetName(), *Player->GetName(), Distance / 100.0f);
			}
			return false;
		}
		// 기획: 플레이어가 생성 장면을 직접 보기 어려운 곳. 시선(조준 방향) 밖이면 등 뒤에서 나와도 된다.
		FVector Eye;
		FRotator EyeRotation;
		Player->GetActorEyesViewPoint(Eye, EyeRotation);
		if (!PDZombieNoiseRules::IsInView(Eye, EyeRotation, PointLocation)) continue;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDZombieSpawnVisible), false, Player);
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Eye, PointLocation, ECC_Visibility, Params))
		{
			if (OutReason)
			{
				*OutReason = FString::Printf(TEXT("%s seen by %s at %.0fm"), *Point.GetName(), *Player->GetName(),
					FVector::Dist(Player->GetActorLocation(), PointLocation) / 100.0f);
			}
			return false;
		}
	}
	// 소음 위치까지 길이 이어져야 한다. 내비게이션이 없는 월드(자동화 테스트)는 경로 확인을 건너뛴다.
	UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Navigation || !Navigation->GetDefaultNavDataInstance()) return true;
	FNavLocation Goal;
	const FVector PathEnd = Navigation->ProjectPointToNavigation(NoiseLocation, Goal, FVector(300.0f, 300.0f, 500.0f))
		? Goal.Location : NoiseLocation;
	const UNavigationPath* Path = Navigation->FindPathToLocationSynchronously(World, PointLocation, PathEnd);
	const bool bConnected = Path && Path->IsValid() && !Path->IsPartial();
	if (!bConnected && OutReason) *OutReason = FString::Printf(TEXT("%s has no path to the noise"), *Point.GetName());
	return bConnected;
}

int32 UPDZombieNoiseSubsystem::TrySpawn(const APDZombieNoiseZone& Zone, const FVector& NoiseLocation, const FName NoiseTag,
	FString& OutBlocked)
{
	const int32 Budget = RemainingBudget;
	if (Budget <= 0)
	{
		OutBlocked = TEXT("raid spawn budget used up");
		return 0;
	}
	TArray<APDZombieSpawnPoint*> Points;
	TArray<FString> Reasons;
	for (APDZombieSpawnPoint* Point : Zone.GetSpawnPoints())
	{
		if (!IsValid(Point)) continue;
		FString Reason;
		if (!Point->GetZombieClass()) Reason = FString::Printf(TEXT("%s has no zombie class"), *Point->GetName());
		else if (IsSpawnPointUsable(*Point, Point->GetActorLocation(), NoiseLocation, &Reason)) Points.Add(Point);
		if (!Reason.IsEmpty()) Reasons.Add(Reason);
	}
	if (Points.IsEmpty())
	{
		OutBlocked = Reasons.IsEmpty() ? FString(TEXT("zone has no spawn points")) : FString::Join(Reasons, TEXT(", "));
		return 0;
	}
	Points.Sort([&NoiseLocation](const APDZombieSpawnPoint& A, const APDZombieSpawnPoint& B)
	{
		return FVector::DistSquared(A.GetActorLocation(), NoiseLocation) < FVector::DistSquared(B.GetActorLocation(), NoiseLocation);
	});
	const int32 Count = FMath::Min(Budget, FMath::RandRange(UPDZombieBalanceData::Get().MinSpawnCount, UPDZombieBalanceData::Get().GetMaxSpawnCount()));
	int32 Spawned = 0;
	TArray<FString> UsedPoints;
	// 자리가 막히면(먼저 나온 개체·플레이어가 서 있음) 같은 포인트의 옆자리, 그다음 가까운 다른 유효 포인트 순으로 빈 자리를 찾는다.
	// 옆자리도 거리·시야·경로 검사를 그대로 거친다. 파견과 같이 조금 겹치면(바닥에 놓인 포인트 등) 가까운 빈 곳으로 옮겨 만들고,
	// 옮길 곳이 없을 만큼 막혔으면 만들지 않는다.
	for (const APDZombieSpawnPoint* Point : Points)
	{
		int32 SpawnedHere = 0;
		for (int32 Slot = 0; Slot < PDZombieNoiseRules::SpawnSlotsPerPoint && Spawned < Count; ++Slot)
		{
			const FVector Location = PDZombieNoiseRules::GetSlotLocation(Point->GetActorLocation(), Point->GetActorRightVector(), Slot);
			if (Slot > 0 && !IsSpawnPointUsable(*Point, Location, NoiseLocation, nullptr)) continue;
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
			APDZombie* Zombie = GetWorld()->SpawnActor<APDZombie>(Point->GetZombieClass(), Location, Point->GetActorRotation(), Params);
			if (!Zombie) continue;
			// 생성 개체는 출발 포인트로 돌아가면 사라지고, 먼저 소음이 난 곳을 조사한다.
			Zombie->SetZombieRole(EPDZombieRole::NoiseSpawned);
			Zombie->SetHomeLocation(Point->GetActorLocation());
			if (APDZombieController* AI = Cast<APDZombieController>(Zombie->GetController())) AI->InvestigateNoise(NoiseLocation, NoiseTag);
			++Spawned;
			++SpawnedHere;
		}
		if (SpawnedHere > 0) UsedPoints.Add(Point->GetName());
		if (Spawned >= Count) break;
	}
	RemainingBudget -= Spawned;
	SpawnedCount += Spawned;
	if (Spawned == 0 && OutBlocked.IsEmpty()) OutBlocked = TEXT("every spawn slot is occupied or not usable");
	UE_LOG(LogPDZombieNoise, Display, TEXT("%s: spawned %d at %s (budget left %d)"), *Zone.GetName(), Spawned,
		UsedPoints.IsEmpty() ? TEXT("-") : *FString::Join(UsedPoints, TEXT(", ")), RemainingBudget);
	return Spawned;
}

#if !UE_BUILD_SHIPPING
namespace PDZombieNoiseDebug
{
	/** 호스트 몸 위치에서 소음을 낸다(개발용). 실제 사격 없이 점수·생성을 시험한다. */
	void MakeNoise(const TArray<FString>& Args, UWorld* World)
	{
		const FName Tag = Args.IsValidIndex(0) ? FName(*Args[0]) : FName(TEXT("Gunshot"));
		const int32 Count = Args.IsValidIndex(1) ? FMath::Max(1, FCString::Atoi(*Args[1])) : 1;
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Body = Controller ? Controller->GetPawn() : nullptr;
		UPDZombieNoiseSubsystem* Noise = UPDZombieNoiseSubsystem::Get(World);
		if (!Body || !Noise || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogPDZombieNoise, Warning, TEXT("PD.Zombie.Noise: needs the host's own body in a game world."));
			return;
		}
		FPDNoiseMessage Message;
		Message.Location = Body->GetActorLocation();
		Message.Instigator = Body;
		Message.NoiseTag = Tag;
		for (int32 Index = 0; Index < Count; ++Index) Noise->ReceiveNoise(Message);
		UE_LOG(LogPDZombieNoise, Display, TEXT("PD.Zombie.Noise %s x%d -> budget left %d, spawned total %d"),
			*Tag.ToString(), Count, Noise->GetRemainingBudget(), Noise->GetSpawnedCount());
	}

	FAutoConsoleCommandWithWorldAndArgs MakeNoiseCommand(
		TEXT("PD.Zombie.Noise"),
		TEXT("호스트 위치에서 좀비 소음 구역 점수용 소음을 낸다(개발용): PD.Zombie.Noise [Gunshot|Explosion] [Count]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MakeNoise));
}
#endif
