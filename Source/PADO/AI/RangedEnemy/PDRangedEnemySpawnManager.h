#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDRangedEnemySpawnManager.generated.h"

class APDRangedEnemy;
class ATargetPoint;
class APawn;

/** 레벨당 하나 배치한다. 기존 원거리 적을 포함해 서버에서만 부족한 인원을 보충한다. */
UCLASS()
class PADO_API APDRangedEnemySpawnManager : public AActor
{
	GENERATED_BODY()
public:
	APDRangedEnemySpawnManager();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AI|Spawn")
	bool bSpawningEnabled = true;
	UPROPERTY(EditAnywhere, Category="AI|Spawn")
	TSubclassOf<APDRangedEnemy> EnemyClass;
	/** 발 위치에 둔 TargetPoint. 회전은 생성할 적의 시작 방향이다. */
	UPROPERTY(EditInstanceOnly, Category="AI|Spawn")
	TArray<TObjectPtr<ATargetPoint>> SpawnPoints;
	UPROPERTY(EditAnywhere, Category="AI|Spawn", meta=(ClampMin="0"))
	int32 TargetAliveCount = 10;
	/** 처음 부족한 수를 채우는 소환은 제외한다. */
	UPROPERTY(EditAnywhere, Category="AI|Spawn", meta=(ClampMin="0"))
	int32 MaxReplacements = 20;
	/** 레이드 시작 인원(1~4인) 순서의 목표 생존 수. 비었거나 그 인원 칸이 없으면 TargetAliveCount를 쓴다. */
	UPROPERTY(EditAnywhere, Category="AI|Spawn")
	TArray<int32> TargetAliveCountByPlayers;
	/** 레이드 시작 인원(1~4인) 순서의 최대 보충 수. 비었거나 그 인원 칸이 없으면 MaxReplacements를 쓴다. */
	UPROPERTY(EditAnywhere, Category="AI|Spawn")
	TArray<int32> MaxReplacementsByPlayers;
	UPROPERTY(EditAnywhere, Category="AI|Spawn", meta=(ClampMin="0", Units="s"))
	float RespawnDelay = 25.0f;
	UPROPERTY(EditAnywhere, Category="AI|Spawn", meta=(ClampMin="0.1", Units="s"))
	float CheckInterval = 3.0f;
	UPROPERTY(EditAnywhere, Category="AI|Spawn", meta=(ClampMin="0", Units="s"))
	float PointReuseDelay = 30.0f;
	UPROPERTY(EditAnywhere, Category="AI|Spawn", meta=(ClampMin="0", Units="cm"))
	float MinPlayerDistance = 3000.0f;
	UFUNCTION(BlueprintPure, Category="AI|Spawn")
	int32 GetReplacementCount() const { return ReplacementCount; }
	/** 레이드 시작 인원으로 정한 목표 생존 수다. 시작 전에는 TargetAliveCount다. */
	int32 GetResolvedTargetAliveCount() const { return ResolvedTargetAliveCount; }
	int32 GetResolvedMaxReplacements() const { return ResolvedMaxReplacements; }
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	/** 시작 인원이 정해지면 목표를 고른다. 인원 조건으로 사라지는 배치 적이 정리된 뒤 다음 검사에서 현재 적을 센다. */
	void HandleRaidStarted(const FGuid& RaidId, int32 StartingPlayers);
	void CheckPopulation();
	bool FindSpawnTransform(const TArray<APawn*>& Players, const TArray<FVector>& Views,
		FTransform& OutTransform, ATargetPoint*& OutPoint) const;
	TArray<TWeakObjectPtr<APDRangedEnemy>> Enemies;
	TArray<double> ReplacementTimes;
	TMap<TWeakObjectPtr<ATargetPoint>, double> PointReadyTimes;
	int32 InitialSpawnsRemaining = 0;
	int32 ReplacementCount = 0;
	int32 ResolvedTargetAliveCount = 0;
	int32 ResolvedMaxReplacements = 0;
	bool bPopulationStarted = false;
	bool bEnemiesCollected = false;
	FTimerHandle CheckTimer;
};
