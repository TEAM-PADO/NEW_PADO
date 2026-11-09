#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "PDAIRangedAttackAbility.generated.h"

class APDWorldItemActor;
class UPDHeldItemComponent;
class UPDWeaponMagazineComponent;
class UPDAIWeaponControlComponent;

/** 한 번의 준비 뒤 방아쇠를 당기는 사격 묶음의 종류다. */
enum class EPDAIVolleyPhase : uint8
{
	None,
	/** 교전 첫 경고사격. 표적 머리 위를 겨눈다. */
	Warning,
	/** 일반 연발. 발마다 조절 가능한 퍼짐을 준다. */
	Burst,
};

UCLASS()
class PADO_API UPDAIRangedAttackAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UPDAIRangedAttackAbility();
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	void BeginPreparation();
	/** 준비가 끝나면 이번 교전의 경고 여부에 따라 경고사격 또는 일반 연발을 시작한다. */
	void FireOnce();
	void PressTrigger();
	/** 방아쇠를 놓은 뒤 다음 경고 발 또는 휴식으로 넘어간다. */
	void HandleTriggerShotsDone();
	/** 발수에 도달하면 즉시 방아쇠를 놓고, 후속 상태 전환만 다음 틱에 한다. */
	void ReleaseTriggerAfterShot();
	/** 사격 묶음을 끝내고 휴식 뒤 다음 준비를 예약한다. */
	void EndVolley();
	/** 방아쇠를 놓고 조준 보정을 지운다. 타이머 예약은 하지 않는다. */
	void AbortVolley();
	float GetWeaponShotInterval() const;
	float GetWeaponSpreadHalfAngle(const AActor& Shooter) const;
	void CancelForLostTarget();
	void HandleLocalShotFired(APDWorldItemActor* Item);

	/** 든 무기가 없으면 능력을 끝내지 않고 재확인을 예약한다. 사격을 멈췄으면 true. */
	bool TryWaitForWeapon();
	/** 기립 요청이 실제로 완료되기 전에는 대체 교전에서도 발사를 허용하지 않는다. */
	bool TryWaitForStanding();
	/** 현재 무기의 탄창이 비었으면 공용 재장전을 요청하거나 진행 중인 재장전을 기다린다. 사격을 멈췄으면 true. */
	bool TryHandleEmptyMagazine();
	void RequestReload(UPDWeaponMagazineComponent& Magazine);
	/** 공격 타이머 하나로 BeginPreparation 재확인을 예약한다. 준비·재확인 타이머가 겹치지 않는다. */
	void ScheduleRecheck(const TCHAR* Reason, float DelaySeconds);
	void StopWatchingReload();
	UPDWeaponMagazineComponent* GetHeldMagazine() const;

	void HandleReloadFinished(UPDWeaponMagazineComponent* Magazine);

	UFUNCTION()
	void HandleHeldItemChanged(APDWorldItemActor* NewHeldItem);

	/** 엄폐 이동·대기가 시작되면 사격을 멈추고, 끝나면 준비부터 다시 한다. */
	void HandleCoverHoldChanged(bool bHold);
	void HandleCoverReloadRequested();
	void RetryCoverReload();

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float PreparationSeconds = 1.5f;

	/** 사격 묶음(경고사격·연발)이 끝난 뒤 다음 준비를 시작하기까지의 시간이다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float VolleyRestSeconds = 0.5f;

	/** 일반 연발을 유지할 시간 범위다. 발 간격은 무기 정의의 ShotInterval을 따른다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Burst", meta=(ClampMin="0.01", Units="s"))
	float BurstDurationMinSeconds = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Burst", meta=(ClampMin="0.01", Units="s"))
	float BurstDurationMaxSeconds = 3.0f;

	/**
	 * 일반 연발에서 발마다 겨냥을 흔드는 원뿔 반각이다. 무기 자체의 퍼짐 위에 더해진다.
	 * 같은 각도라도 멀수록 빗나가는 거리가 커지므로 PIE에서 거리별 명중률을 보며 조정한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Burst", meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float BurstSpreadHalfAngle = 2.0f;

	/** 교전 첫 경고사격의 발 수다. 짧은 연발로 바꿀 때 늘린다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Warning Shot", meta=(ClampMin="1"))
	int32 WarningShotCount = 1;

	/** 경고사격 발 사이 간격이다. 무기 발사 간격보다 짧으면 무기 간격을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Warning Shot", meta=(ClampMin="0.0"))
	float WarningShotIntervalSeconds = 0.3f;

	/** 무기 퍼짐 위에 더하는 각도 여유다. 경고 탄이 퍼짐으로 표적에 들어오지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Warning Shot", meta=(ClampMin="0.0", ClampMax="30.0", Units="deg"))
	float WarningShotMissMarginDegrees = 2.0f;

	/** 표적 머리 위에 더 띄우는 높이다. 총구가 눈보다 낮아 생기는 탄도 차이를 덮는다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Warning Shot", meta=(ClampMin="0.0", Units="cm"))
	float WarningShotClearanceCm = 60.0f;

	/** 재장전 요청이 거부되거나 중간에 끊겼을 때 다시 확인하기까지의 시간이다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float ReloadRetrySeconds = 1.0f;

	/** 표적은 있지만 든 무기가 없을 때 다시 확인하기까지의 시간이다. 무기를 들면 기다리지 않고 바로 이어간다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float WeaponRecheckSeconds = 1.0f;

	/** 준비·방아쇠 안전 시간·휴식·재확인이 함께 쓰는 하나의 타이머다. 겹쳐 돌지 않는다. */
	FTimerHandle AttackTimer;
	FTimerHandle TriggerReleaseTimer;
	EPDAIVolleyPhase VolleyPhase = EPDAIVolleyPhase::None;
	bool bPressingTrigger = false;
	bool bReleasePendingAfterPress = false;
	bool bTriggerReleasedForVolley = false;
	/** 경고사격에서 더 쏠 발 수다. 일반 연발은 시간으로 종료한다. */
	int32 ShotsRemaining = 0;
	TWeakObjectPtr<UPDHeldItemComponent> ShotHeldItems;
	FDelegateHandle ShotFiredHandle;
	FDelegateHandle CoverHoldHandle;
	FDelegateHandle CoverReloadHandle;
	bool bCoverReloadRequested = false;

	TWeakObjectPtr<UPDAIWeaponControlComponent> WeaponControlComponent;
	FDelegateHandle ReloadFinishedHandle;

	/** 마지막으로 남긴 대기 원인(재장전 실패·무기 없음)이다. 같은 원인이 이어지면 다시 로그를 남기지 않는다. */
	FString LastWaitReason;
};
