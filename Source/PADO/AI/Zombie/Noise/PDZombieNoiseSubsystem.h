// 포함 기능
// - 카르카스 기획 §2 "소음에 따른 추가 생성"(서버): 플레이어 총성·폭발을 소음 구역 점수로 모으고, 10점이면 가까운 유효 생성 포인트에서
//   일반 좀비 1~2마리를 만든다. 레이드 전체 생성 예산(시작 인원 1~4명 → 4/6/8/10)을 공유한다
// - 주변 좀비의 청각 반응(AI Perception)과는 별도로 처리한다
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "PDZombieNoiseSubsystem.generated.h"

class APDZombieNoiseZone;
class APDZombieSpawnPoint;
struct FPDNoiseMessage;

/** 기획 첫 플레이 시험값과 계산. */
namespace PDZombieNoiseRules
{
	constexpr int32 GunshotPoints = 1;
	constexpr int32 ExplosionPoints = 3;
	/** 점수 상한이자 생성 기준. */
	constexpr int32 SpawnScore = 10;
	/** 이 간격마다 모든 구역 점수가 1점 준다. */
	constexpr float DecayInterval = 2.0f;
	/** 생성에 성공한 구역은 이 시간 동안 다시 생성하지 않는다. */
	constexpr float ZoneReuseSeconds = 45.0f;
	constexpr int32 MinSpawnCount = 1;
	constexpr int32 MaxSpawnCount = 2;
	/** 플레이어가 이 거리 안에서 생성 포인트를 화면에 두고 직접 보고 있으면 그 포인트는 쓰지 않는다(생성 장면을 보기 어렵게). */
	constexpr float SpawnVisibleDistance = 3000.0f;
	/** 시선 방향 기준 이 수평 반각 안이면 화면에 보이는 것으로 본다(카메라 화각보다 약간 넓게). */
	constexpr float SpawnViewHalfAngleDegrees = 60.0f;
	/** 이 거리 안의 포인트는 보는 방향과 관계없이 쓰지 않는다(돌아보자마자 코앞에서 나오지 않게). */
	constexpr float SpawnNearBlockDistance = 1000.0f;
	/** 한 포인트에서 찾아보는 자리 수(가운데, 오른쪽·왼쪽 1칸, 오른쪽·왼쪽 2칸). 자리가 막히면 다음 자리, 다 막히면 다음 포인트. */
	constexpr int32 SpawnSlotsPerPoint = 5;
	/** 자리 사이 간격. */
	constexpr float SpawnSlotSpacing = 120.0f;

	/** 소음 태그별 점수. 총 Gunshot 1점, 폭발 Explosion 3점, 그 밖은 0. */
	PADO_API int32 GetPoints(FName NoiseTag);
	/** 시점(눈 위치·시선 회전)에서 지점이 화면 안(수평 반각 SpawnViewHalfAngleDegrees)에 있는지. 가림은 보지 않는다. */
	PADO_API bool IsInView(const FVector& Eye, const FRotator& ViewRotation, const FVector& Point);
	/** 레이드 시작 인원 1~4명 → 추가 생성 예산 4/6/8/10. 범위 밖은 가까운 값을 쓴다. */
	PADO_API int32 GetRaidBudget(int32 StartingPlayerCount);
	/** 포인트 위치·오른쪽 방향 기준 Slot번째 자리: 0 가운데, 1 오른쪽, 2 왼쪽, 3 오른쪽 2칸, 4 왼쪽 2칸. */
	PADO_API FVector GetSlotLocation(const FVector& PointLocation, const FVector& PointRight, int32 Slot);
}

UCLASS()
class PADO_API UPDZombieNoiseSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UPDZombieNoiseSubsystem* Get(const UObject* WorldContext);

	void RegisterZone(APDZombieNoiseZone& Zone);
	void UnregisterZone(APDZombieNoiseZone& Zone);

	/** 서버에서 소음 하나를 집계한다. 플레이어가 낸 총성·폭발만 센다. 메시지로 받거나 개발 명령·테스트에서 부른다. */
	void ReceiveNoise(const FPDNoiseMessage& Message);
	/** 모든 구역 점수를 1점 줄인다(DecayInterval마다). */
	void DecayScores();

	int32 GetZoneScore(const APDZombieNoiseZone& Zone) const;
	/** 남은 생성 예산. 실제 레이드는 시작 확정 전과 종료 중에는 0을 반환한다. */
	int32 GetRemainingBudget();
	/** 이 월드에서 소음으로 만든 좀비 수. */
	int32 GetSpawnedCount() const { return SpawnedCount; }

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDZombieNoiseTest;
#endif
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	struct FZoneState
	{
		int32 Score = 0;
		float ReuseTime = 0.0f;
		/** 10점인데 생성하지 못한 이유를 남길 다음 시각(사격마다 남지 않게). */
		float NextBlockedLogTime = 0.0f;
		float NextSpawnCheckTime = 0.0f;
	};

	void HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message);
	APDZombieNoiseZone* FindZone(const FVector& Location) const;
	/** 만든 좀비 수. 예산·유효 포인트가 없으면 0이고 점수 소비를 보류하며 OutBlocked에 이유를 적는다. */
	int32 TrySpawn(const APDZombieNoiseZone& Zone, const FVector& NoiseLocation, FName NoiseTag, FString& OutBlocked);
	/** 쓸 수 없으면 OutReason에 이유(플레이어가 보고 있음·경로 없음)를 적는다. */
	bool IsSpawnPointUsable(const APDZombieSpawnPoint& Point, const FVector& PointLocation,
		const FVector& NoiseLocation, FString* OutReason = nullptr) const;
	bool RefreshRaidBudget();
	bool HasServerAuthority() const;

	TMap<TWeakObjectPtr<APDZombieNoiseZone>, FZoneState> Zones;
	FGameplayMessageListenerHandle NoiseListener;
	FTimerHandle DecayTimer;
	FGuid BudgetRaidId;
	int32 RemainingBudget = INDEX_NONE;
	int32 SpawnedCount = 0;
};
