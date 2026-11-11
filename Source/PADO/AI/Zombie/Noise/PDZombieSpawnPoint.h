// 포함 기능
// - 소음으로 추가 일반 좀비가 나오는 생성 포인트(레벨 배치). 플레이어가 생성 장면을 보기 어렵고 소음 위치까지 길이 이어지는 곳에 둔다
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDZombieSpawnPoint.generated.h"

class APDZombie;

UCLASS()
class PADO_API APDZombieSpawnPoint : public AActor
{
	GENERATED_BODY()

public:
	APDZombieSpawnPoint();

	/** 생성할 때 불러온다. 생성자에서 BP를 불러오면 엔진 시작 초기에 애님 BP가 로드돼 애니메이션 서브시스템이 빠진다. */
	TSubclassOf<APDZombie> GetZombieClass() const;
	void SetZombieClass(TSubclassOf<APDZombie> InClass);

protected:
	/** 이 포인트에서 나오는 좀비. 기본은 일반 좀비 BP. */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Noise")
	TSoftClassPtr<APDZombie> ZombieClass;
};
