// 포함 기능
// - 좀비가 플레이어 총성·폭발을 좀비 BP에서 정한 거리로 듣게 한다(무기 데이터의 소음 거리와 무관)
// - 플레이어가 쏜 탄이 좀비 근처를 지나가거나 근처에 맞으면 쏜 쪽을 경계해 수색하게 한다
// - 플레이어 발소리를 이동 방식(질주·달리기·천천히 걷기·앉기)별 좀비 BP 거리로 듣게 한다(벽 너머 감쇠, 다시 듣기 대기)
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "PDZombieHearingSubsystem.generated.h"

class APawn;
struct FPDNoiseMessage;

namespace PDZombieHearingRules
{
	enum class ENoiseKind : uint8 { None, Gunshot, Explosion, Footstep };
	/** 플레이어 이동 방식. 방식마다 좀비가 발소리를 듣는 거리가 다르다. */
	enum class EFootstep : uint8 { None, Crouch, Walk, Run, Sprint };

	/** 좀비가 발소리를 듣고 조사할 때 쓰는 소음 이름. */
	PADO_API extern const FName FootstepNoiseTag;

	/** 근처 탄 판정용 조준선 길이(무기 조준 판정 거리와 같음). */
	constexpr float ShotTraceDistance = 10000.0f;

	/** 좀비가 자기 거리 규칙으로 듣는 소음 종류(총성·폭발·발소리). 그 밖의 소리는 엔진 청각(좀비 컨트롤러)으로 듣는다. */
	PADO_API ENoiseKind Classify(FName NoiseTag);
	/** 땅 위 이동 상태로 발소리 종류를 정한다. 앉기 > 질주 > 천천히 걷기(걷기·조준 요청 또는 걷기 속도 이하) > 달리기. */
	PADO_API EFootstep ClassifyFootstep(bool bMovingOnGround, float Speed2D, bool bCrouching, bool bSlowWalkRequested, bool bSprinting, float WalkingSpeed);
}

/**
 * 서버에서 `Message.AI.Noise`를 받아 좀비마다 청각 거리·근처 탄 거리를 판정한다.
 * 총성·폭발은 엔진 청각 대신 이 판정만 따른다(좀비 컨트롤러가 엔진 청각의 같은 소리를 무시).
 */
UCLASS()
class PADO_API UPDZombieHearingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 소음 하나를 판정한다. 메시지로 받거나 테스트에서 부른다. */
	void ReceiveNoise(const FPDNoiseMessage& Message);

	/** 쏜 사람 시점·조준 방향으로 선을 추적해 탄이 가는 끝점(맞은 곳 또는 최대 거리)을 구한다. */
	bool FindShotEnd(const APawn& Shooter, FVector& OutEnd) const;
	/**
	 * 플레이어 발소리 하나를 판정한다. 그 플레이어 위치에서 좀비별 거리 안이면 그곳을 조사한다.
	 * 벽·바닥이 막으면 거리에 좀비 BP 배율을 곱하고, 한 번 들은 좀비는 다시 듣기 대기 동안 건너뛴다.
	 */
	void HandleFootstep(APawn& Player, PDZombieHearingRules::EFootstep Kind);
	/** 좀비 눈에서 플레이어까지 벽·바닥이 막고 있다. */
	bool IsFootstepBlocked(const APawn& Listener, const APawn& Player) const;

protected:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	void HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message);
	bool HasServerAuthority() const;
	/** 모든 플레이어의 이동 방식을 확인해 발소리를 낸다(서버, 좀비 밸런스 데이터의 발소리 확인 간격마다). */
	void CheckFootsteps();
	void ScheduleFootstepCheck();

	FGameplayMessageListenerHandle NoiseListener;
	FTimerHandle FootstepTimer;
};
