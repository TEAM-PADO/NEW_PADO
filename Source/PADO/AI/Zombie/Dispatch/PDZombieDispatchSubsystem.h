// 포함 기능
// - 카르카스 기획 §3 "빅원의 방해 좀비 파견"(서버): 실제 레이드 시작 60초 뒤 첫 파견, 이후 30초마다 반복하고 파견 3초 전 동굴에서 포효한다
//   회차당 시작 인원(1~4명)만큼, 살아 있는 파견 개체는 4/6/8/10마리까지. 빅원이 빈사·사망하면 새 파견만 멈추고 나온 개체는 남는다
//   레이드가 끝나면 일정과 파견 개체를 정리한다. 소음 추가 생성 예산과는 따로 센다
// - 파견 개체(역할 Disruptor)가 쫓을 유효 대상 규칙을 컨트롤러와 함께 쓴다
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "PDZombieDispatchSubsystem.generated.h"

class APDRaidGameState;
class APDZombie;
class APDZombieDispatchPoint;
class UPDZombieBalanceData;

/** 파견 계산. 시간·마리 수 같은 밸런스 값은 데이터 에셋(UPDZombieBalanceData, DA_ZombieBalance)에서 읽는다. */
namespace PDZombieDispatchRules
{
	/** 레이드 시작부터 첫 파견까지. */
	PADO_API float GetFirstDispatchDelay();
	/** 파견 사이 간격. */
	PADO_API float GetDispatchInterval();
	/** 파견 몇 초 전에 포효로 알리는지(첫 파견·간격보다 길지 않게). */
	PADO_API float GetWarningLeadSeconds();
	/** 시작 인원별 회차당 마리 수(기본 1~4). 범위 밖은 가까운 값을 쓴다. */
	PADO_API int32 GetWaveCount(int32 StartingPlayerCount);
	/** 시작 인원별 동시에 살아 있는 파견 개체 상한(기본 4/6/8/10). */
	PADO_API int32 GetAliveCap(int32 StartingPlayerCount);
}

UCLASS()
class PADO_API UPDZombieDispatchSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UPDZombieDispatchSubsystem* Get(const UObject* WorldContext);

	void RegisterPoint(APDZombieDispatchPoint& Point);
	void UnregisterPoint(APDZombieDispatchPoint& Point);

	/**
	 * 서버: 지금부터 일정을 잡는다(57초 포효 → 60초 첫 파견 → 30초마다). 이미 시작했던 레이드 ID는 다시 잡지 않는다.
	 * bInIgnoreBigOne은 개발용으로, 빅원이 없는 시험 맵에서 모든 지점을 쓴다.
	 * bInDevOverride는 개발 명령용으로, 레이드 시작이 확정되지 않은 월드(세션 없이 PIE로 연 레이드 맵)에서도 일정을 돌린다.
	 */
	void StartSchedule(const FGuid& RaidId, int32 StartingPlayerCount, bool bInIgnoreBigOne = false, bool bInDevOverride = false);
	/** 서버: 일정을 멈춘다. bRemoveDispatched면 나와 있는 파견 개체도 지운다(레이드 종료). */
	void StopSchedule(bool bRemoveDispatched);
	/** 서버(개발용): 일정이 없으면 빅원 없이·레이드 시작 확인 없이 시작하고, 다음 회차를 바로 예고한다. */
	void TriggerWaveNow();

	bool IsScheduled() const { return bScheduleActive; }
	/** 살아 있는 파견 개체 수(상한 계산 기준). */
	int32 GetAliveDispatchedCount();
	int32 GetWarningCount() const { return WarningCount; }
	int32 GetDispatchedTotal() const { return DispatchedTotal; }

	/** 파견 개체가 쫓을 수 있는 대상: 플레이어가 조종하고 살아 있으며(빈사 제외), 레이드 중이면 탈출·실패·이탈하지 않은 참가자. */
	static bool IsValidTarget(const AActor* Candidate);
	/** 위치에서 가장 가까운 유효 대상. 없으면 null. */
	static AActor* FindNearestTarget(const UWorld& World, const FVector& Location);
	static int32 CountValidTargets(const UWorld& World);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDZombieDispatchTest;
#endif
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	bool HasServerAuthority() const;
	void HandleRaidStarted(const FGuid& RaidId, int32 StartingPlayerCount);
	UFUNCTION()
	void HandleRaidStateChanged();
	/** 레이드 게임모드가 없는 월드(시험 맵·테스트)와 개발 명령 일정은 진행 중으로 본다(레이드 전체 종료 중은 제외). */
	bool IsRaidActive() const;
	void ScheduleWarning(float Delay);
	void HandleWarning();
	void HandleSpawn();
	/**
	 * 지금 파견에 쓸 수 있는 지점(빅원이 살아 있는 지점, 개발용이면 전부).
	 * @return 빅원을 연결한 지점이 있었는데 모두 빅원이 쓰러졌으면 true(새 파견 종료).
	 */
	bool GatherActivePoints(TArray<APDZombieDispatchPoint*>& OutPoints) const;
	int32 GetFreeSlots();
	APDZombie* SpawnAt(APDZombieDispatchPoint& Point, int32 Index);
	/** 파견할 개체의 표적: 살아 있는 파견 개체가 가장 적게 쫓는 유효 참가자, 같으면 위치에서 가까운 사람. */
	AActor* PickDispatchTarget(const FVector& Location) const;

	TArray<TWeakObjectPtr<APDZombieDispatchPoint>> Points;
	TArray<TWeakObjectPtr<APDZombie>> Dispatched;
	TWeakObjectPtr<APDRaidGameState> BoundRaid;
	FDelegateHandle RaidStartedHandle;
	FTimerHandle WarningTimer;
	FTimerHandle SpawnTimer;
	/** 레이드 동안 밸런스 에셋을 메모리에 잡아 둔다. 값은 매번 UPDZombieBalanceData::Get()으로 읽는다. */
	UPROPERTY(Transient)
	TObjectPtr<const UPDZombieBalanceData> Balance;
	FGuid StartedRaidId;
	int32 StartingPlayers = 0;
	int32 WarningCount = 0;
	int32 DispatchedTotal = 0;
	int32 NextPointIndex = 0;
	bool bScheduleActive = false;
	bool bIgnoreBigOne = false;
	bool bDevOverride = false;
};
