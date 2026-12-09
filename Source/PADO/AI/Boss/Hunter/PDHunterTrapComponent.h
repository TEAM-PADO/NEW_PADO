// 포함 기능
// - 사냥꾼 덫 투척 주기: 교전 8초 뒤 첫 투척, 이후 손에서 놓은 시점부터 8초. 1회 1개, 동작 0.8초(0.4초에 놓음)
// - 시작 인원별 동시 상한 4/6/8/10. 비행·활성화 대기·활성·속박 중인 덫을 모두 센다
// - 상한에서는 가장 오래된 미발동 활성 덫을 교체한다. 새 덫이 실제로 생성된 뒤에 제거하고,
//   비행·활성화 대기·속박 중인 덫은 교체하지 않는다(교체할 덫이 없으면 투척 보류)
// - 후보: 사냥꾼 중심 Donut EQS. 투척 가능 시에만 비동기 조회한다
// - 착지 실패: 쿨타임 대신 1.5초 뒤 다시 던진다(연속 2번까지, 넘으면 성공할 때까지 보통 쿨타임). 실패 지점 2m 안 후보는 20초 동안 쓰지 않는다
// - 발밑 덫: 샷건 교전 뒤 이탈을 시작할 때 발밑에 1개를 떨어뜨린다. 투척 쿨타임과 무관하고 동작 없이 이동을 이어 간다.
//   착지 판정·상한·교체 규칙은 던진 덫과 같다. 착지 실패는 투척 재시도(쿨타임 반환·실패 지점)에 세지 않는다
// - 보스 사망·귀환 완료·레이드 종료 시 남은 덫과 속박 전체 정리
// - 투척 시작 소리: 서버는 시작할 때, 클라이언트는 시작 시각 복제(OnRep)로 각자 재생한다
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDHunterTrapComponent.generated.h"

class APDHunterTrap;
class UEnvQuery;
class USoundAttenuation;
class USoundBase;
struct FEnvQueryResult;

UCLASS()
class PADO_API UPDHunterTrapComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDHunterTrapComponent();

	/**
	 * 서버 판단마다 부른다. Target은 교전 상태일 때만 넘기고, 수색·귀환 중에는 nullptr로 새 투척을 보류한다.
	 * nullptr이면 아직 놓지 않은 투척을 취소한다(실제 투척으로 세지 않는다).
	 */
	void UpdateThrow(AActor* Target);
	/** 남은 덫을 모두 제거하고(각 덫이 속박을 푼다) 투척과 주기를 초기화한다. */
	void ClearTraps();
	/**
	 * 서버. 던진 덫이 실제 착지 판정을 마치면 덫이 부른다. Location은 착지(실패면 충돌) 지점이다.
	 * 실패면 쿨타임을 짧은 재투척 대기로 돌려주고(연속 상한까지) 그 지점 주변 후보를 잠시 뺀다. 성공이면 연속 실패 수를 지운다.
	 */
	void NotifyTrapLanded(bool bLanded, const FVector& Location);
	/** 덫이 부르는 착지 알림. 발밑에 떨어뜨린 덫이면 투척 재시도 규칙에 세지 않는다. */
	void NotifyTrapLanded(const APDHunterTrap& Trap, bool bLanded, const FVector& Location);
	/**
	 * 서버. 이탈을 시작할 때 부른다. 사냥꾼 발밑에 덫 1개를 떨어뜨린다(투척 쿨타임·투척 동작과 무관).
	 * 상한이면 가장 오래된 미발동 활성 덫을 교체하고, 교체할 덫이 없거나 발밑 가까이 다른 덫이 있으면 놓지 않는다.
	 * 착지 판정은 던진 덫과 같다(바닥이 안 맞으면 사라진다). 실제로 생성했으면 true.
	 */
	bool DropTrapAtFeet();

	/** 투척 동작 중. 이동·공격은 이 동안 멈춘다. */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Trap")
	bool IsThrowing() const { return ThrowStartServerTime > 0.0f; }
	/** 투척 동작을 시작한 서버 시각. 애니메이션 연결용이다. 0이면 투척 중이 아니다. */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Trap")
	float GetThrowStartServerTime() const { return ThrowStartServerTime; }
	/**
	 * 서버. 투척 동작이 끝난(완료·취소) 뒤 무기 자세가 돌아오는 중이다. 투척 중이거나 이 동안에는 공격을 시작·발사하지 않는다.
	 * 종료 시각은 투척이 끝날 때 한 번만 정하고, 시간이 지나면 저절로 풀린다(애니메이션 신호를 기다리지 않는다).
	 */
	bool IsWeaponReturning() const;
	bool IsThrowingOrReturning() const { return IsThrowing() || IsWeaponReturning(); }

protected:
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UEnvQuery> TrapQuery;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.1", Units="s"))
	float QueryRetrySeconds = 1.0f;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 임시 외형(Cube)의 기본 덫. 실제 덫 BP로 바꾼다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap")
	TSubclassOf<APDHunterTrap> TrapClass;
	/** 레이드 시작 인원 1~4명의 동시 상한. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap")
	TArray<int32> MaxTrapsByStartingPlayerCount = {4, 6, 8, 10};
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float FirstThrowDelay = 8.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float ThrowCooldown = 8.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float ThrowSeconds = 0.8f;
	/** 투척 동작 중 손에서 놓는 시점. 명세에 없어 시험값이다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float ReleaseSeconds = 0.4f;
	/**
	 * 투척 동작이 끝난 뒤 사격을 다시 허용하기까지의 무기 자세 복귀 시간(서버 시각).
	 * ABP는 투척 클립(1.53초)을 ThrowSeconds 안에 재생하고 투척 가중치를 FInterpTo로 내린다. 그 복귀 속도에 맞춰 조정한다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float WeaponReturnSeconds = 0.3f;
	/** 착지에 실패하면 쿨타임(ThrowCooldown) 대신 이 시간 뒤 다시 던질 수 있다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Retry", meta=(ClampMin="0.0", Units="s"))
	float LandingFailRetrySeconds = 1.5f;
	/**
	 * 연속 착지 실패 중 빠른 재투척으로 돌려줄 횟수. 넘으면 성공 착지가 나올 때까지 보통 쿨타임을 그대로 둔다.
	 * 덫만 계속 던지는 것을 막는 상한이다. 0이면 돌려주지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Retry", meta=(ClampMin="0"))
	int32 MaxLandingFailRetries = 2;
	/** 착지 실패 지점에서 이 거리 안의 후보는 FailedSpotSeconds 동안 고르지 않는다(같은 곳에 다시 던지지 않는다). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Retry", meta=(ClampMin="0.0", Units="cm"))
	float FailedSpotRadius = 200.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Retry", meta=(ClampMin="0.0", Units="s"))
	float FailedSpotSeconds = 20.0f;
	/** 발밑 덫: 이 거리 안에 다른 덫이 있으면 놓지 않는다(겹침 방지). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Drop", meta=(ClampMin="0.0", Units="cm"))
	float DropMinSpacing = 200.0f;
	/** 발밑 덫을 떨어뜨리는 처음 아래 방향 속도. 캡슐 중심에서 바닥까지 짧게 떨어진다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Drop", meta=(ClampMin="0.0", Units="cm/s"))
	float DropSpeed = 400.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="cm"))
	float MinThrowDistance = 300.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="cm"))
	float MaxThrowDistance = 2500.0f;
	/** 플레이어 발밑·다른 덫과 이보다 가까운 후보는 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="cm"))
	float MinSpacing = 200.0f;
	/** 표적 횡이동 방향으로 이만큼 앞 지점에 가까운 후보를 먼저 고른다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="cm"))
	float LeadDistance = 200.0f;
	/** 위 지점에서 이 거리 안의 후보를 1순위로 본다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="cm"))
	float LeadRadius = 150.0f;
	/** 플레이어 발밑에서 이 거리 안의 후보를 2순위(플레이어 주변 이동로)로 본다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="cm"))
	float NearPlayerRadius = 500.0f;
	/** 캡슐 중심 기준 손 높이. 투척 시작 위치다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(Units="cm"))
	float ThrowHeight = 50.0f;
	/** 0에 가까울수록 높은 포물선이다(SuggestProjectileVelocity_CustomArc). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.05", ClampMax="0.95"))
	float ThrowArc = 0.5f;
	/** 투척 동작을 시작할 때(놓기 ReleaseSeconds 전) 사냥꾼 위치에서 낸다. 서버·클라이언트가 각자 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Sound")
	TObjectPtr<USoundBase> ThrowSound;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Sound")
	TObjectPtr<USoundAttenuation> ThrowSoundAttenuation;
	/** ThrowSoundAttenuation이 없을 때 쓰는 기본 거리 감쇠(선형 구). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Sound", meta=(ClampMin="0.0", Units="cm"))
	float ThrowSoundInnerRadius = 200.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap|Sound", meta=(ClampMin="1.0", Units="cm"))
	float ThrowSoundFalloffDistance = 2000.0f;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDHunterTrapThrowTest;
	friend class FPDHunterTrapLandingTest;
	friend class FPDHunterTrapLandingRetryTest;
	friend class FPDHunterShotgunGateTest;
	friend class FPDHunterTrapDropTest;
	friend class FPDHunterChargeTest;
	friend class FPDHunterHitAwarenessTest;
#endif
	void CancelQuery();
	void OnQueryFinished(TSharedPtr<FEnvQueryResult> Result);
	int32 QueryID = INDEX_NONE;
	float NextQueryTime = 0.0f;
	TWeakObjectPtr<AActor> QueryTarget;
	TArray<FVector> QueryLocations;
	/** 후보를 우선순위대로 보고 던질 수 있는 첫 후보의 위치를 돌려준다. */
	bool FindThrowGoal(const AActor& Target, FVector& OutGoal) const;
	/** 지금 손 위치에서 Goal로 던질 수 있는지(거리·플레이어/덫 간격·투척 경로) 보고 발사 속도를 돌려준다. */
	bool CanThrowTo(const FVector& Goal, const TArray<FVector>& PlayerFeet, FVector& OutVelocity) const;
	TArray<FVector> GetPlayerFeet() const;
	FVector GetThrowStart() const;
	bool ReleaseTrap();
	void EndThrow();
	int32 CountTraps();
	/** 시작 인원으로 정한 동시 상한. 설정 범위 밖이면 INDEX_NONE(투척 안 함). */
	int32 GetTrapLimit() const;
	/** 상한에서 교체할 덫: 가장 먼저 생성된 미발동 활성(Armed) 덫. 없으면 nullptr. */
	APDHunterTrap* FindReplaceableTrap() const;

	TArray<TWeakObjectPtr<APDHunterTrap>> Traps;
	/** 발밑에 떨어뜨렸고 아직 착지 알림이 오지 않은 덫. */
	TArray<TWeakObjectPtr<APDHunterTrap>> DroppedTraps;
	/** 성공 착지 없이 이어진 착지 실패 수. 빠른 재투척 상한에 쓴다. */
	int32 ConsecutiveLandingFailures = 0;
	struct FFailedSpot
	{
		FVector Location;
		float ExpireTime;
	};
	/** 최근 착지 실패 지점. 만료 전에는 주변 후보를 고르지 않는다. */
	TArray<FFailedSpot> FailedSpots;
	bool IsNearFailedSpot(const FVector& Location) const;
	/** 0이면 이번 교전의 첫 투척 시각을 아직 정하지 않았다. 서버 시각. */
	float NextThrowTime = 0.0f;
	/** 투척을 시작할 때 고른 후보 위치. 손에서 놓는 순간 다시 확인한다. */
	FVector ThrowGoal = FVector::ZeroVector;
	bool bReleased = false;
	/** 무기 자세 복귀가 끝나는 월드 시각(서버). 투척 종료 때만 정한다. */
	float WeaponReturnEndTime = 0.0f;
	/** 서버에서는 월드 시각이 GameState 서버 시각과 같다. */
	UPROPERTY(ReplicatedUsing=OnRep_ThrowStartServerTime)
	float ThrowStartServerTime = 0.0f;
	UFUNCTION()
	void OnRep_ThrowStartServerTime(float PreviousThrowStartServerTime);
	void PlayThrowSound();
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> DefaultThrowSoundAttenuation;
};
