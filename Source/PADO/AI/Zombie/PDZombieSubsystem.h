// 포함 기능
// - 서버의 살아 있는 좀비 목록
// - 같은 표적을 쫓는 좀비들의 접근 자리 배정: 표적 앞쪽 반원(최대 180도) 안에서 각도를 나눠 한 줄로 몰리지 않게 하고,
//   뒤쪽은 비워 퇴로를 남긴다(카르카스 기획: 접근 위치를 나눠 길목과 퇴로를 읽을 수 있게)
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "PDZombieSubsystem.generated.h"

class APDZombie;

UCLASS()
class PADO_API UPDZombieSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UPDZombieSubsystem* Get(const UObject* WorldContext);

	void Register(APDZombie& Zombie);
	void Unregister(APDZombie& Zombie);
	int32 GetZombieCount() const;

	/** 이 좀비가 표적에게 다가갈 자리. 혼자 쫓거나 이미 가까우면 false(직접 추적으로 붙는다). */
	bool GetApproachPoint(const APDZombie& Zombie, const AActor& Target, FVector& OutPoint) const;

	/**
	 * 표적 기준 접근 방향을 고른다. 쫓는 좀비들이 있는 방향의 평균을 가운데로 두고, 최대 MaxArcDegrees 안에서
	 * 최대 MaxStepDegrees 간격으로 나눈다. 원래 놓인 순서를 유지해 서로 길을 가로지르지 않게 하고, 결과는 입력 순서대로다.
	 */
	static void ComputeApproachDirections(const FVector& TargetLocation, const TArray<FVector>& ChaserLocations,
		TArray<FVector>& OutDirections);

	/** 자리는 표적 중심에서 이 거리(cm). 공격 시작 거리 안쪽이라 도착하면 그 자리에서 공격한다. */
	static constexpr float ApproachRadius = 150.0f;
	/** 표적과의 수평 거리가 이보다 가까우면 자리 대신 직접 추적한다(cm). */
	static constexpr float EngageDistance = 500.0f;
	static constexpr float MaxArcDegrees = 180.0f;
	static constexpr float MaxStepDegrees = 45.0f;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TArray<TWeakObjectPtr<APDZombie>> Zombies;
};
