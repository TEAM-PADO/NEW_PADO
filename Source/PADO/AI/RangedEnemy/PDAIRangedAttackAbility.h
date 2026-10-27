#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "PDAIRangedAttackAbility.generated.h"

class APDWorldItemActor;
class UPDHeldItemComponent;
class UPDWeaponMagazineComponent;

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
	void FireOnce();
	void CancelForLostTarget();
	void HandleLocalShotFired(APDWorldItemActor* Item);

	/** 든 무기가 없으면 능력을 끝내지 않고 재확인을 예약한다. 사격을 멈췄으면 true. */
	bool TryWaitForWeapon();
	/** 현재 무기의 탄창이 비었으면 공용 재장전을 요청하거나 진행 중인 재장전을 기다린다. 사격을 멈췄으면 true. */
	bool TryHandleEmptyMagazine();
	void RequestReload(UPDWeaponMagazineComponent& Magazine);
	/** 공격 타이머 하나로 BeginPreparation 재확인을 예약한다. 준비·재확인 타이머가 겹치지 않는다. */
	void ScheduleRecheck(const TCHAR* Reason, float DelaySeconds);
	void StopWatchingReload();
	UPDWeaponMagazineComponent* GetHeldMagazine() const;

	UFUNCTION()
	void HandleReloadStateChanged(bool bIsReloading, float ReloadEndServerTime);

	UFUNCTION()
	void HandleHeldItemChanged(APDWorldItemActor* NewHeldItem);

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float PreparationSeconds = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float ShotIntervalSeconds = 2.0f;

	/** 재장전 요청이 거부되거나 중간에 끊겼을 때 다시 확인하기까지의 시간이다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float ReloadRetrySeconds = 1.0f;

	/** 표적은 있지만 든 무기가 없을 때 다시 확인하기까지의 시간이다. 무기를 들면 기다리지 않고 바로 이어간다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.01"))
	float WeaponRecheckSeconds = 1.0f;

	FTimerHandle AttackTimer;
	TWeakObjectPtr<UPDHeldItemComponent> ShotHeldItems;
	FDelegateHandle ShotFiredHandle;

	/** 완료를 기다리는 재장전의 탄창이다. 기다리는 동안만 상태 변경을 구독한다. */
	TWeakObjectPtr<UPDWeaponMagazineComponent> WatchedMagazine;

	/** 마지막으로 남긴 대기 원인(재장전 실패·무기 없음)이다. 같은 원인이 이어지면 다시 로그를 남기지 않는다. */
	FString LastWaitReason;
};
