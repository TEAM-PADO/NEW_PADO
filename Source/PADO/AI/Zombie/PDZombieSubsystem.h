// 포함 기능
// - 서버의 살아 있는 좀비 목록
// - 같은 표적을 쫓는 좀비들의 접근 자리 배정: 표적 앞쪽 반원(최대 180도) 안에서 각도를 나눠 한 줄로 몰리지 않게 하고,
//   뒤쪽은 비워 퇴로를 남긴다(카르카스 기획: 접근 위치를 나눠 길목과 퇴로를 읽을 수 있게)
// - 못 닿는 표적(지붕 위 등)에게서 숨을 자리 고르기: 표적 눈에 안 보이는 가까운 내비 위 자리를 좀비마다 다르게 잡아 둔다
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "PDZombieSubsystem.generated.h"

class APDZombie;
struct FCollisionQueryParams;

UCLASS()
class PADO_API UPDZombieSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UPDZombieSubsystem* Get(const UObject* WorldContext);

	void Register(APDZombie& Zombie);
	void Unregister(APDZombie& Zombie);
	int32 GetZombieCount() const;
	const TArray<TWeakObjectPtr<APDZombie>>& GetZombies() const { return Zombies; }

	/** 이 좀비가 표적에게 다가갈 자리. 혼자 쫓거나 이미 가까우면 false(직접 추적으로 붙는다). */
	bool GetApproachPoint(const APDZombie& Zombie, const AActor& Target, FVector& OutPoint) const;

	/**
	 * 표적 기준 접근 방향을 고른다. 쫓는 좀비들이 있는 방향의 평균을 가운데로 두고, 최대 포위 각도 안에서
	 * 최대 자리 사이 각도 간격으로 나눈다(좀비 밸런스 데이터 '포위'). 원래 놓인 순서를 유지해 서로 길을 가로지르지 않게 하고, 결과는 입력 순서대로다.
	 */
	static void ComputeApproachDirections(const FVector& TargetLocation, const TArray<FVector>& ChaserLocations,
		TArray<FVector>& OutDirections);

	/**
	 * 못 닿는 표적에게서 숨을 자리를 고르고 이 좀비 몫으로 잡아 둔다. 좀비 주변 내비 위에서 표적 눈에 안 보이고,
	 * 다른 좀비가 잡은 자리와 떨어져 있고, 걸어갈 수 있는 가장 가까운 곳이다. 없으면 false(잡아 둔 자리도 지운다).
	 */
	bool FindHidePoint(const APDZombie& Zombie, const AActor& Target, float SearchRadius, FVector& OutPoint);
	/** 그 자리에 선 좀비가 지금도 표적 눈에 안 보인다. */
	bool IsHidePointValid(const APDZombie& Zombie, const AActor& Target, const FVector& Point) const;
	void ReleaseHidePoint(const APDZombie& Zombie);

	/**
	 * 후보 바닥 점(가까운 순) 중 StartIndex부터 처음으로 조건에 맞는 점의 순번. 없으면 INDEX_NONE.
	 * 조건: 눈 위치에서 그 점에 선 몸의 가슴·머리로 가는 선이 모두 막히고, 이미 잡힌 자리에서 Spacing 넘게 떨어짐.
	 */
	static int32 PickHiddenPoint(const UWorld& World, const FVector& Eye, const TArray<FVector>& Candidates, int32 StartIndex,
		float HalfHeight, const TArray<FVector>& Taken, float Spacing, const FCollisionQueryParams& Params);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** 표적과 모든 좀비를 뺀 시야 선 추적 설정. 좀비 몸은 엄폐물로 치지 않는다. */
	FCollisionQueryParams MakeSightParams(const AActor& Target) const;

	TArray<TWeakObjectPtr<APDZombie>> Zombies;
	/** 좀비별로 잡아 둔 숨을 자리. */
	TMap<TWeakObjectPtr<const APDZombie>, FVector> HidePoints;
};
