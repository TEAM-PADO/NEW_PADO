// 포함 기능
// - 소음 점수를 모으는 구역(레벨 배치 상자). 소음은 발생 위치가 속한 구역 하나에 기록한다
// - 이 구역의 소음으로 좀비가 나올 생성 포인트 목록
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDZombieNoiseZone.generated.h"

class APDZombieSpawnPoint;
class UBoxComponent;

UCLASS()
class PADO_API APDZombieNoiseZone : public AActor
{
	GENERATED_BODY()

public:
	APDZombieNoiseZone();

	bool ContainsPoint(const FVector& WorldLocation) const;
	/** 겹친 구역 중 가장 작은 구역을 고를 때 쓴다. */
	float GetVolume() const;
	const TArray<TObjectPtr<APDZombieSpawnPoint>>& GetSpawnPoints() const { return SpawnPoints; }
	void SetSpawnPoints(const TArray<APDZombieSpawnPoint*>& Points);
	float GetBlockedSpawnRetrySeconds() const { return BlockedSpawnRetrySeconds; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Noise")
	TObjectPtr<UBoxComponent> Bounds;
	/** 이 구역에서 소음 점수가 차면 좀비가 나올 수 있는 생성 포인트. 소음 위치에 가까운 유효 포인트부터 쓴다. */
	UPROPERTY(EditInstanceOnly, Category="PADO|Zombie|Noise")
	TArray<TObjectPtr<APDZombieSpawnPoint>> SpawnPoints;
	/**
	 * 성능: 점수가 찼는데 생성하지 못했으면(모든 포인트가 보이거나 길이 없음 등) 이 시간 동안 다시 시도하지 않는다.
	 * 시도마다 포인트·옆자리마다 길 찾기를 바로 하므로, 연사 중 0.25초마다 반복하지 않게 한다.
	 */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Noise", meta=(ClampMin="0.25", Units="s"))
	float BlockedSpawnRetrySeconds = 2.0f;
};
