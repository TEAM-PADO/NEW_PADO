#include "PDZombieDispatchSubsystem.h"

#include "PDZombieDispatchPoint.h"
#include "PADO/AI/Zombie/PDZombieBalanceData.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/AI/Zombie/PDZombieController.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieDispatch, Log, All);

namespace PDZombieDispatchRules
{
	float GetFirstDispatchDelay() { return UPDZombieBalanceData::Get().FirstDispatchDelay; }
	float GetDispatchInterval() { return UPDZombieBalanceData::Get().DispatchInterval; }
	float GetWarningLeadSeconds() { return UPDZombieBalanceData::Get().GetWarningLeadSeconds(); }

	int32 GetWaveCount(const int32 StartingPlayerCount)
	{
		return UPDZombieBalanceData::Get().DispatchWaveCount.Get(StartingPlayerCount);
	}

	int32 GetAliveCap(const int32 StartingPlayerCount)
	{
		return UPDZombieBalanceData::Get().DispatchAliveCap.Get(StartingPlayerCount);
	}
}

UPDZombieDispatchSubsystem* UPDZombieDispatchSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UPDZombieDispatchSubsystem>() : nullptr;
}

bool UPDZombieDispatchSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UPDZombieDispatchSubsystem::HasServerAuthority() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

void UPDZombieDispatchSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!HasServerAuthority()) return;
	APDRaidGameState* Raid = InWorld.GetGameState<APDRaidGameState>();
	if (!Raid) return;
	BoundRaid = Raid;
	RaidStartedHandle = Raid->OnRaidStarted().AddUObject(this, &ThisClass::HandleRaidStarted);
	Raid->OnRaidStateChanged.AddDynamic(this, &ThisClass::HandleRaidStateChanged);
	// 레이드 전체 종료(호스트 이탈)는 참가자 변경 알림으로 온다.
	Raid->OnRaidParticipantsChanged.AddDynamic(this, &ThisClass::HandleRaidStateChanged);
	// 시작 알림을 놓친 늦은 연결: 공개 조회에는 시작 시각이 없어 지금부터 60초를 센다(§12 예외 규칙).
	FGuid RaidId;
	int32 Players = 0;
	if (Raid->TryGetRaidStartInfo(RaidId, Players)) StartSchedule(RaidId, Players);
}

void UPDZombieDispatchSubsystem::Deinitialize()
{
	if (APDRaidGameState* Raid = BoundRaid.Get())
	{
		Raid->OnRaidStarted().Remove(RaidStartedHandle);
		Raid->OnRaidStateChanged.RemoveDynamic(this, &ThisClass::HandleRaidStateChanged);
		Raid->OnRaidParticipantsChanged.RemoveDynamic(this, &ThisClass::HandleRaidStateChanged);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WarningTimer);
		World->GetTimerManager().ClearTimer(SpawnTimer);
	}
	Super::Deinitialize();
}

void UPDZombieDispatchSubsystem::RegisterPoint(APDZombieDispatchPoint& Point)
{
	Points.AddUnique(&Point);
	// 일정이 이미 돌고 있을 때 나중에 들어온 지점(스트리밍 등)도 첫 파견 전에 개체 클래스를 미리 불러 둔다.
	if (bScheduleActive && HasServerAuthority()) Point.PreloadZombieClass();
}

void UPDZombieDispatchSubsystem::UnregisterPoint(APDZombieDispatchPoint& Point)
{
	Points.Remove(&Point);
}

void UPDZombieDispatchSubsystem::HandleRaidStarted(const FGuid& RaidId, const int32 StartingPlayerCount)
{
	StartSchedule(RaidId, StartingPlayerCount);
}

void UPDZombieDispatchSubsystem::HandleRaidStateChanged()
{
	const APDRaidGameState* Raid = BoundRaid.Get();
	if (!Raid || !HasServerAuthority()) return;
	if (Raid->IsRaidClosing() || Raid->HasMatchEnded()) StopSchedule(true);
}

bool UPDZombieDispatchSubsystem::IsRaidActive() const
{
	const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	if (!Raid) return true;
	if (Raid->IsRaidClosing()) return false;
	// 개발 명령 일정은 레이드 시작 확정(세션·출격 기록 저장)을 기다리지 않는다.
	if (bDevOverride) return true;
	FGuid RaidId;
	int32 Players = 0;
	return Raid->TryGetRaidStartInfo(RaidId, Players);
}

void UPDZombieDispatchSubsystem::StartSchedule(const FGuid& RaidId, const int32 StartingPlayerCount, const bool bInIgnoreBigOne,
	const bool bInDevOverride)
{
	if (!HasServerAuthority()) return;
	if (RaidId.IsValid() && RaidId == StartedRaidId) return;
	StartedRaidId = RaidId;
	StartingPlayers = FMath::Clamp(StartingPlayerCount, 1, 4);
	Balance = &UPDZombieBalanceData::Get();
	bIgnoreBigOne = bInIgnoreBigOne;
	bDevOverride = bInDevOverride;
	bScheduleActive = true;
	WarningCount = 0;
	// 성능: 파견 개체 클래스(방해 좀비 BP)를 지금 비동기로 불러 둔다. 첫 파견(60초) 때 동기 로드로 멈칫하지 않게 한다.
	for (const TWeakObjectPtr<APDZombieDispatchPoint>& Entry : Points)
	{
		if (APDZombieDispatchPoint* Point = Entry.Get()) Point->PreloadZombieClass();
	}
	ScheduleWarning(PDZombieDispatchRules::GetFirstDispatchDelay() - PDZombieDispatchRules::GetWarningLeadSeconds());
	UE_LOG(LogPDZombieDispatch, Display, TEXT("dispatch scheduled: %d player(s), first wave in %.0fs%s%s"), StartingPlayers,
		PDZombieDispatchRules::GetFirstDispatchDelay(), bIgnoreBigOne ? TEXT(" (ignoring BigOne)") : TEXT(""),
		bDevOverride ? TEXT(" (dev command)") : TEXT(""));
}

void UPDZombieDispatchSubsystem::StopSchedule(const bool bRemoveDispatched)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WarningTimer);
		World->GetTimerManager().ClearTimer(SpawnTimer);
	}
	const bool bWasActive = bScheduleActive;
	bScheduleActive = false;
	int32 Removed = 0;
	if (bRemoveDispatched)
	{
		for (const TWeakObjectPtr<APDZombie>& Zombie : Dispatched)
		{
			if (APDZombie* Body = Zombie.Get())
			{
				Body->Destroy();
				++Removed;
			}
		}
		Dispatched.Reset();
	}
	if (bWasActive || Removed > 0)
	{
		UE_LOG(LogPDZombieDispatch, Display, TEXT("dispatch stopped (removed %d dispatched zombie(s))"), Removed);
	}
}

void UPDZombieDispatchSubsystem::TriggerWaveNow()
{
	if (!HasServerAuthority()) return;
	if (!bScheduleActive) StartSchedule(FGuid::NewGuid(), GetWorld()->GetNumPlayerControllers(), true, true);
	// 예약된 예고·생성을 지우고 지금 예고한다. 생성 뒤 다음 회차는 평소 간격으로 다시 잡힌다.
	GetWorld()->GetTimerManager().ClearTimer(WarningTimer);
	GetWorld()->GetTimerManager().ClearTimer(SpawnTimer);
	HandleWarning();
}

int32 UPDZombieDispatchSubsystem::GetAliveDispatchedCount()
{
	Dispatched.RemoveAll([](const TWeakObjectPtr<APDZombie>& Zombie) { return !Zombie.IsValid() || !Zombie->IsAlive(); });
	return Dispatched.Num();
}

int32 UPDZombieDispatchSubsystem::GetFreeSlots()
{
	return FMath::Max(0, PDZombieDispatchRules::GetAliveCap(StartingPlayers) - GetAliveDispatchedCount());
}

void UPDZombieDispatchSubsystem::ScheduleWarning(const float Delay)
{
	GetWorld()->GetTimerManager().SetTimer(WarningTimer, FTimerDelegate::CreateUObject(this, &ThisClass::HandleWarning),
		FMath::Max(Delay, UE_KINDA_SMALL_NUMBER), false);
}

bool UPDZombieDispatchSubsystem::GatherActivePoints(TArray<APDZombieDispatchPoint*>& OutPoints) const
{
	bool bAnyLinked = false;
	for (const TWeakObjectPtr<APDZombieDispatchPoint>& Entry : Points)
	{
		APDZombieDispatchPoint* Point = Entry.Get();
		if (!Point) continue;
		if (bIgnoreBigOne)
		{
			OutPoints.Add(Point);
			continue;
		}
		if (!Point->GetBigOne())
		{
			UE_LOG(LogPDZombieDispatch, Warning, TEXT("%s has no BigOne linked; skipped"), *Point->GetName());
			continue;
		}
		bAnyLinked = true;
		if (Point->IsBigOneAlive()) OutPoints.Add(Point);
	}
	return bAnyLinked && OutPoints.IsEmpty();
}

void UPDZombieDispatchSubsystem::HandleWarning()
{
	if (!bScheduleActive) return;
	if (!IsRaidActive())
	{
		StopSchedule(true);
		return;
	}
	TArray<APDZombieDispatchPoint*> Active;
	if (GatherActivePoints(Active))
	{
		UE_LOG(LogPDZombieDispatch, Display, TEXT("BigOne is down; no more dispatch"));
		StopSchedule(false);
		return;
	}
	const int32 FreeSlots = GetFreeSlots();
	const int32 Targets = CountValidTargets(*GetWorld());
	if (Active.IsEmpty() || FreeSlots <= 0 || Targets <= 0)
	{
		// 상한·유효 참가자 없음·지점 없음이면 이번 회차를 건너뛰고 다음 주기까지 기다린다(헛 포효 없음).
		UE_LOG(LogPDZombieDispatch, Log, TEXT("wave skipped (points %d, free slots %d, targets %d)"), Active.Num(), FreeSlots, Targets);
		ScheduleWarning(PDZombieDispatchRules::GetDispatchInterval());
		return;
	}
	for (APDZombieDispatchPoint* Point : Active) Point->MulticastPlayWarning();
	++WarningCount;
	GetWorld()->GetTimerManager().SetTimer(SpawnTimer, FTimerDelegate::CreateUObject(this, &ThisClass::HandleSpawn),
		PDZombieDispatchRules::GetWarningLeadSeconds(), false);
	UE_LOG(LogPDZombieDispatch, Display, TEXT("warning %d: dispatch in %.0fs"), WarningCount, PDZombieDispatchRules::GetWarningLeadSeconds());
}

void UPDZombieDispatchSubsystem::HandleSpawn()
{
	if (!bScheduleActive) return;
	if (!IsRaidActive())
	{
		StopSchedule(true);
		return;
	}
	// 예고 뒤 빅원이 쓰러졌으면 예약한 생성을 취소하고 새 파견을 끝낸다.
	TArray<APDZombieDispatchPoint*> Active;
	if (GatherActivePoints(Active))
	{
		UE_LOG(LogPDZombieDispatch, Display, TEXT("BigOne went down after the warning; dispatch cancelled"));
		StopSchedule(false);
		return;
	}
	const int32 Count = FMath::Min(PDZombieDispatchRules::GetWaveCount(StartingPlayers), GetFreeSlots());
	int32 Spawned = 0;
	if (!Active.IsEmpty() && CountValidTargets(*GetWorld()) > 0)
	{
		TMap<APDZombieDispatchPoint*, int32> PerPoint;
		for (int32 Attempt = 0; Attempt < Count; ++Attempt)
		{
			APDZombieDispatchPoint* Point = Active[NextPointIndex++ % Active.Num()];
			int32& Index = PerPoint.FindOrAdd(Point);
			if (SpawnAt(*Point, Index++)) ++Spawned;
		}
	}
	UE_LOG(LogPDZombieDispatch, Display, TEXT("dispatched %d (alive %d / cap %d)"), Spawned, GetAliveDispatchedCount(),
		PDZombieDispatchRules::GetAliveCap(StartingPlayers));
	ScheduleWarning(PDZombieDispatchRules::GetDispatchInterval() - PDZombieDispatchRules::GetWarningLeadSeconds());
}

APDZombie* UPDZombieDispatchSubsystem::SpawnAt(APDZombieDispatchPoint& Point, const int32 Index)
{
	const TSubclassOf<APDZombie> ZombieClass = Point.GetZombieClass();
	if (!ZombieClass) return nullptr;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
	APDZombie* Zombie = GetWorld()->SpawnActor<APDZombie>(ZombieClass, Point.GetSpawnLocation(Index), Point.GetActorRotation(), Params);
	if (!Zombie) return nullptr;
	// 파견 역할이면 시야와 관계없이 유효 참가자를 계속 쫓는다(시험 맵에 미리 놓은 방해 좀비는 시야 기반 그대로).
	Zombie->SetZombieRole(EPDZombieRole::Disruptor);
	Zombie->SetHomeLocation(Zombie->GetActorLocation());
	if (!Zombie->GetController()) Zombie->SpawnDefaultController();
	if (APDZombieController* AI = Cast<APDZombieController>(Zombie->GetController()))
	{
		FVector Exit;
		if (Point.GetExitLocation(Exit)) AI->SetDispatchExit(Exit);
		// 여러 명이면 쫓기는 수가 적은 사람부터 나눠 맡긴다. 표적이 무효가 되면 컨트롤러가 가장 가까운 사람으로 바꾼다.
		AI->AssignDispatchTarget(PickDispatchTarget(Zombie->GetActorLocation()));
		AI->RefreshDecision();
	}
	Dispatched.Add(Zombie);
	++DispatchedTotal;
	return Zombie;
}

AActor* UPDZombieDispatchSubsystem::PickDispatchTarget(const FVector& Location) const
{
	AActor* Best = nullptr;
	int32 BestChasers = TNumericLimits<int32>::Max();
	double BestDistance = TNumericLimits<double>::Max();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Pawn = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!IsValidTarget(Pawn)) continue;
		int32 Chasers = 0;
		for (const TWeakObjectPtr<APDZombie>& Entry : Dispatched)
		{
			const APDZombie* Body = Entry.Get();
			const APDZombieController* AI = Body && Body->IsAlive() ? Cast<APDZombieController>(Body->GetController()) : nullptr;
			if (AI && AI->GetTarget() == Pawn) ++Chasers;
		}
		const double Distance = FVector::DistSquared(Pawn->GetActorLocation(), Location);
		if (Chasers < BestChasers || (Chasers == BestChasers && Distance < BestDistance))
		{
			Best = Pawn;
			BestChasers = Chasers;
			BestDistance = Distance;
		}
	}
	return Best;
}

bool UPDZombieDispatchSubsystem::IsValidTarget(const AActor* Candidate)
{
	const APawn* Pawn = Cast<APawn>(Candidate);
	if (!IsValid(Pawn) || !Pawn->IsPlayerControlled()) return false;
	// 빈사(기절)·사망은 표적이 아니다. 쓰러진 동료를 소생할 틈을 둔다.
	if (const APDCharacterBase* Body = Cast<APDCharacterBase>(Pawn); Body && !Body->IsAlive()) return false;
	const UWorld* World = Pawn->GetWorld();
	const APDRaidGameState* Raid = World ? World->GetGameState<APDRaidGameState>() : nullptr;
	if (!Raid || Raid->GetRaidParticipants().IsEmpty()) return true;
	if (Raid->IsRaidClosing()) return false;
	const FPDRaidParticipant* Participant = Raid->FindRaidParticipant(Pawn->GetPlayerState());
	return Participant && !Participant->bLeaving &&
		(Participant->State == EPDRaidParticipantState::Active || Participant->State == EPDRaidParticipantState::Extracting);
}

AActor* UPDZombieDispatchSubsystem::FindNearestTarget(const UWorld& World, const FVector& Location)
{
	AActor* Best = nullptr;
	double BestDistance = TNumericLimits<double>::Max();
	for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Pawn = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!IsValidTarget(Pawn)) continue;
		const double Distance = FVector::DistSquared(Pawn->GetActorLocation(), Location);
		if (Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = Pawn;
		}
	}
	return Best;
}

int32 UPDZombieDispatchSubsystem::CountValidTargets(const UWorld& World)
{
	int32 Count = 0;
	for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
	{
		if (IsValidTarget(It->IsValid() ? It->Get()->GetPawn() : nullptr)) ++Count;
	}
	return Count;
}

#if !UE_BUILD_SHIPPING
namespace PDZombieDispatchDebug
{
	/** 개발용: PD.Zombie.Dispatch [Now|Start|Stop] [NoBoss]. Now는 다음 회차를 바로 예고(일정이 없으면 빅원 없이 시작). */
	void Run(const TArray<FString>& Args, UWorld* World)
	{
		UPDZombieDispatchSubsystem* Dispatch = UPDZombieDispatchSubsystem::Get(World);
		if (!Dispatch || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogPDZombieDispatch, Warning, TEXT("PD.Zombie.Dispatch: needs a server game world."));
			return;
		}
		const FString Mode = Args.IsValidIndex(0) ? Args[0] : TEXT("Now");
		const bool bNoBoss = Args.ContainsByPredicate([](const FString& Arg) { return Arg.Equals(TEXT("NoBoss"), ESearchCase::IgnoreCase); });
		if (Mode.Equals(TEXT("Stop"), ESearchCase::IgnoreCase))
		{
			Dispatch->StopSchedule(true);
		}
		else if (Mode.Equals(TEXT("Start"), ESearchCase::IgnoreCase))
		{
			// 실제 일정(57초 포효·60초 첫 파견·30초 간격). 레이드 시작이 확정되지 않은 레이드 맵 PIE에서도 돈다.
			Dispatch->StopSchedule(false);
			Dispatch->StartSchedule(FGuid::NewGuid(), World->GetNumPlayerControllers(), bNoBoss, true);
		}
		else
		{
			Dispatch->TriggerWaveNow();
		}
	}

	FAutoConsoleCommandWithWorldAndArgs Command(
		TEXT("PD.Zombie.Dispatch"),
		TEXT("빅원 방해 좀비 파견 시험(개발용): PD.Zombie.Dispatch [Now|Start|Stop] [NoBoss]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
