// 포함 기능
// - 카르카스 기획 §2 "소음에 따른 추가 생성"(서버): 플레이어 총성·폭발을 소음 구역 점수로 모으고, 10점이면 가까운 유효 생성 포인트에서
//   일반 좀비 1~2마리를 만든다. 레이드 전체 생성 예산(시작 인원 1~4명 → 4/6/8/10)을 공유한다(값은 데이터 에셋 DA_ZombieBalance, 괄호는 기본값)
// - 주변 좀비의 청각 반응(AI Perception)과는 별도로 처리한다
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "PDZombieNoiseSubsystem.generated.h"

class APDZombieNoiseZone;
class APDZombieSpawnPoint;
class UPDZombieBalanceData;
struct FPDNoiseMessage;

/**
 * 소음 생성 계산. 점수·예산·생성 금지 거리 같은 밸런스 값은 데이터 에셋(UPDZombieBalanceData, DA_ZombieBalance)에서 읽는다.
 * 아래 상수는 배치 모양(자리 수·간격)이라 코드에 둔다.
 */
namespace PDZombieNoiseRules
{
	/** 한 포인트에서 찾아보는 자리 수(가운데, 오른쪽·왼쪽 1칸, 오른쪽·왼쪽 2칸). 자리가 막히면 다음 자리, 다 막히면 다음 포인트. */
	constexpr int32 SpawnSlotsPerPoint = 5;
	/** 자리 사이 간격. */
	constexpr float SpawnSlotSpacing = 120.0f;

	/** 소음 태그별 점수(데이터 에셋의 총성·폭발 점수). 그 밖은 0. */
	PADO_API int32 GetPoints(FName NoiseTag);
	/** 시점(눈 위치·시선 회전)에서 지점이 화면 안(데이터 에셋의 수평 반각)에 있는지. 가림은 보지 않는다. */
	PADO_API bool IsInView(const FVector& Eye, const FRotator& ViewRotation, const FVector& Point);
	/** 레이드 시작 인원별 누적 생성 예산(데이터 에셋). 인원 범위 밖은 가까운 값을 쓴다. */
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
	/** 레이드 동안 밸런스 에셋을 메모리에 잡아 둔다. 값은 매번 UPDZombieBalanceData::Get()으로 읽는다. */
	UPROPERTY(Transient)
	TObjectPtr<const UPDZombieBalanceData> Balance;
	FGuid BudgetRaidId;
	int32 RemainingBudget = INDEX_NONE;
	int32 SpawnedCount = 0;
};
