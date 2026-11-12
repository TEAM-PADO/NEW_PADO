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

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Noise")
	TObjectPtr<UBoxComponent> Bounds;
	/** 이 구역에서 소음 점수가 차면 좀비가 나올 수 있는 생성 포인트. 소음 위치에 가까운 유효 포인트부터 쓴다. */
	UPROPERTY(EditInstanceOnly, Category="PADO|Zombie|Noise")
	TArray<TObjectPtr<APDZombieSpawnPoint>> SpawnPoints;
};
