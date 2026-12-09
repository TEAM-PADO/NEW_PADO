// 포함 기능
// - 옥토 천장 좀비 낙하 지점. 맵(옥토 구역 천장 바로 아래)에 배치한다. 옥토 돌 투척의 내려찍는 순간 옥토가 구역 안 지점 중에서 고른다.
// - 고른 지점: 서버가 모든 기기에 예고 FX(천장 먼지·돌 부스러기)를 띄우고, 예고 시간 뒤 이 위치 바로 아래에 좀비를 만들어 떨어뜨린다.
// - 예고 FX는 연출이라 순서 보장 없는 멀티캐스트로 보낸다(늦게 들어온 참가자에게 다시 띄우지 않는다).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDOctoZombieDropPoint.generated.h"

class UFXSystemAsset;

UCLASS()
class PADO_API APDOctoZombieDropPoint : public AActor
{
	GENERATED_BODY()

public:
	APDOctoZombieDropPoint();

	/** 좀비 캡슐 위쪽이 놓일 높이(액터 위치). 좀비는 캡슐 반 높이만큼 아래에 만든다. */
	FVector GetDropLocation() const { return GetActorLocation(); }

	/** 모든 기기에서 이 지점에 예고 FX를 띄운다(서버가 부른다). 데디케이티드 서버는 띄우지 않는다. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayWarning(UFXSystemAsset* System, float Scale);
};
