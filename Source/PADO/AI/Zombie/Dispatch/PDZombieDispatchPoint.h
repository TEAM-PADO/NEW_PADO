// 포함 기능
// - 빅원이 방해 좀비를 내보내는 동굴 안 파견 지점(레벨 배치). 연결한 빅원이 살아 있을 때만 쓰인다
// - 파견 3초 전 이 위치에서 포효를 모든 기기에 한 번 재생하고, 출구 위치를 지정하면 파견 개체가 먼저 그곳을 지난다
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDZombieDispatchPoint.generated.h"

class APDCharacterBase;
class APDZombie;
class USoundAttenuation;
class USoundBase;
struct FStreamableHandle;

UCLASS()
class PADO_API APDZombieDispatchPoint : public AActor
{
	GENERATED_BODY()

public:
	APDZombieDispatchPoint();

	/** 생성할 때 불러온다. 생성자에서 BP를 불러오면 엔진 시작 초기에 애님 BP가 로드된다. */
	TSubclassOf<APDZombie> GetZombieClass() const;
	void SetZombieClass(TSubclassOf<APDZombie> InClass);
	/**
	 * 서버: 파견 개체 클래스를 미리 비동기로 불러와 이 지점이 있는 동안 메모리에 잡아 둔다(파견 일정 시작 때 서브시스템이 부른다).
	 * 첫 파견(레이드 60초) 때 BP를 동기로 불러오며 멈칫하지 않게 한다. 이미 불러왔거나 요청 중이면 아무것도 하지 않는다.
	 */
	void PreloadZombieClass();

	APDCharacterBase* GetBigOne() const { return BigOne; }
	void SetBigOne(APDCharacterBase* InBigOne) { BigOne = InBigOne; }
	/** 연결한 빅원이 살아 있으면 true. 빅원이 없거나 빈사·사망이면 false. */
	bool IsBigOneAlive() const;

	/** 출구 월드 위치. 지정하지 않았으면 false. */
	bool GetExitLocation(FVector& OutLocation) const;
	/** 출구를 이 지점 기준 위치로 정한다(0이면 출구 없음). 스크립트·테스트용. */
	void SetExitLocation(const FVector& InRelativeLocation) { ExitLocation = InRelativeLocation; }
	/** Index번째 개체가 나올 위치. 한 지점에서 여러 마리가 겹치지 않게 옆으로 비켜 세운다. */
	FVector GetSpawnLocation(int32 Index) const;

	/** 서버: 파견 예고 포효를 모든 기기에 한 번 재생한다. */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastPlayWarning();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 이 지점의 파견을 허락하는 빅원. 빅원이 빈사·사망하면 새 파견을 멈춘다. */
	UPROPERTY(EditInstanceOnly, Category="PADO|Zombie|Dispatch")
	TObjectPtr<APDCharacterBase> BigOne;

	/** 파견 개체. 기본은 방해 좀비 BP. */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Dispatch")
	TSoftClassPtr<APDZombie> ZombieClass;

	/** 동굴 출구(이 지점 기준 위치, 뷰포트에서 끌어 옮김). 0이면 출구 없이 바로 표적에게 간다. */
	UPROPERTY(EditInstanceOnly, Category="PADO|Zombie|Dispatch", meta=(MakeEditWidget))
	FVector ExitLocation = FVector::ZeroVector;

	/** 파견 3초 전 이 위치에서 재생하는 포효. 비우면 소리 없이 파견만 한다. 팀이 사용 권한을 확인한 음원을 쓴다. */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Dispatch")
	TObjectPtr<USoundBase> WarningSound;

	/** 포효의 방향·거리 감쇠. 비우면 음원 자체 설정을 따른다(감쇠 없는 음원은 방향 없이 어디서나 같은 크기). */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Dispatch")
	TObjectPtr<USoundAttenuation> WarningAttenuation;

private:
	/** 미리 불러온 파견 개체 클래스를 잡아 두는 핸들. */
	TSharedPtr<FStreamableHandle> ZombieClassLoad;
};
