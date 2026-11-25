// 포함 기능
// - 소음으로 추가 일반 좀비가 나오는 생성 포인트(레벨 배치). 플레이어가 생성 장면을 보기 어렵고 소음 위치까지 길이 이어지는 곳에 둔다
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDZombieSpawnPoint.generated.h"

class APDZombie;
struct FStreamableHandle;

UCLASS()
class PADO_API APDZombieSpawnPoint : public AActor
{
	GENERATED_BODY()

public:
	APDZombieSpawnPoint();

	/** 생성할 때 불러온다. 생성자에서 BP를 불러오면 엔진 시작 초기에 애님 BP가 로드돼 애니메이션 서브시스템이 빠진다. */
	TSubclassOf<APDZombie> GetZombieClass() const;
	void SetZombieClass(TSubclassOf<APDZombie> InClass);
	/**
	 * 서버: 좀비 클래스를 미리 비동기로 불러와 이 포인트가 있는 동안 메모리에 잡아 둔다(구역 등록 때 소음 서브시스템이 부른다).
	 * 첫 소음 생성 때 BP를 동기로 불러오며 멈칫하지 않게 한다. 이미 불러왔거나 요청 중이면 아무것도 하지 않는다.
	 */
	void PreloadZombieClass();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 이 포인트에서 나오는 좀비. 기본은 일반 좀비 BP. */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Noise")
	TSoftClassPtr<APDZombie> ZombieClass;

private:
	/** 미리 불러온 좀비 클래스를 잡아 두는 핸들. */
	TSharedPtr<FStreamableHandle> ZombieClassLoad;
};
