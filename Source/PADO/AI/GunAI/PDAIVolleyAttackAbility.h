// 포함 기능
// - 총 AI(드론·센트리) 공용 사격 순서. 준비 → 연발(임의 발 수) → 휴식을 반복한다. 엄폐·경고사격은 없다
// - 사격 판정·탄약·연출은 든 총기의 공용 Fire Action이 한다. 이 능력은 공용 무기 조작(방아쇠·재장전)만 부른다
// - 연발마다 표적 부위를 다시 고르고 추가 퍼짐을 준다. 사선이 막히거나 몸·포탑이 표적을 덜 향했으면 쏘지 않고 다시 확인한다
// - 탄창이 비면 공용 재장전을 요청하고, 채운 뒤 잠시 쉬었다가 다시 준비한다
#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "PDAIVolleyAttackAbility.generated.h"

class APDGunAICharacter;
class APDGunAIController;
class APDWorldItemActor;
class UPDAIWeaponControlComponent;
class UPDHeldItemComponent;
class UPDWeaponMagazineComponent;

UCLASS()
class PADO_API UPDAIVolleyAttackAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UPDAIVolleyAttackAbility();
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** 지금 사격 묶음 중이다(방아쇠를 누르는 동안과 발 사이). */
	bool IsFiringVolley() const { return bVolleyActive; }

protected:
	/** 교전을 시작하고 첫 연발까지 기다리는 시간. 무기 전개 모션이 이 동안 재생된다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Timing", meta=(ClampMin="0.0", Units="s"))
	float PreparationSeconds = 1.0f;
	/** 한 연발의 발 수(최소~최대 사이 임의값). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Volley", meta=(ClampMin="1"))
	int32 MinShotsPerVolley = 4;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Volley", meta=(ClampMin="1"))
	int32 MaxShotsPerVolley = 8;
	/** 연발 사이에 쉬는 시간(최소~최대 사이 임의값). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Volley", meta=(ClampMin="0.0", Units="s"))
	float MinVolleyRestSeconds = 0.8f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Volley", meta=(ClampMin="0.0", Units="s"))
	float MaxVolleyRestSeconds = 1.6f;
	/**
	 * 발마다 겨냥을 흔드는 원뿔 반각. 무기 자체의 퍼짐(이동 중 배율 포함) 위에 더해진다.
	 * 같은 각도라도 멀수록 빗나가는 거리가 커지므로 PIE에서 거리별 명중률을 보며 조정한다. 시험값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Volley", meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float VolleySpreadHalfAngle = 2.5f;
	/** 탄창을 다시 채운 뒤 다음 연발까지 더 쉬는 시간. 재장전 몽타주가 없는 AI 총기의 재장전 시간 역할이다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Timing", meta=(ClampMin="0.0", Units="s"))
	float ReloadPauseSeconds = 2.0f;
	/** 사선이 막혔거나 무기·탄약이 없을 때 다시 확인하기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Timing", meta=(ClampMin="0.05", Units="s"))
	float RecheckSeconds = 0.3f;
	/** 몸(드론은 수평 정면, 센트리는 포탑 조준)이 표적에서 이 각도보다 돌아가 있으면 연발을 시작하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|AI|Gun|Volley", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float MaxFacingErrorDegrees = 35.0f;

private:
	/** 한 발 뒤 할 일. 방아쇠를 누르는 호출 안에서 나간 발은 누름이 끝난 뒤 처리한다. */
	enum class EAfterShot : uint8 { Continue, Repress, Finish };
	APDGunAICharacter* GetBody() const;
	APDGunAIController* GetGunController() const;
	/** 준비가 끝났다. 탄창·사선을 확인하고 연발을 시작하거나 다시 기다린다. */
	void StartVolley();
	void PressTrigger();
	/** 한 발이 나갔다. 발 수를 세고 연발을 마치거나, 단발 무기면 다음 발에 방아쇠를 다시 당긴다. */
	void HandleLocalShotFired(APDWorldItemActor* Item);
	void ApplyAfterShot(EAfterShot After);
	/** 방아쇠를 누른 뒤나 발이 나간 뒤 이 시간 안에 다음 발이 없으면(막힘) 연발을 끝낸다. */
	void ArmWatchdog();
	void HandleWatchdog();
	/** 방아쇠를 놓고, 무기 쪽 발사 처리가 끝난 다음 틱에 연발을 마친다. */
	void ReleaseTriggerAndFinish();
	void FinishVolleyWithRest();
	/** 연발을 끝내고 휴식 뒤 다음 연발을 예약한다. */
	void FinishVolley(float RestSeconds);
	/** 방아쇠를 놓고 조준 보정을 지운다. 예약은 하지 않는다. */
	void AbortVolley();
	void Schedule(float Seconds, void (UPDAIVolleyAttackAbility::*Function)());
	void HandleReloadFinished(UPDWeaponMagazineComponent* Magazine);
	UFUNCTION()
	void HandleHeldItemChanged(APDWorldItemActor* NewHeldItem);
	float GetWeaponShotInterval() const;
	const class UPDFireActionDefinition* GetHeldFireDefinition() const;
	void CancelForLostTarget();

	FTimerHandle StepTimer;
	FTimerHandle WatchdogTimer;
	TWeakObjectPtr<UPDHeldItemComponent> HeldItems;
	TWeakObjectPtr<UPDAIWeaponControlComponent> WeaponControl;
	FDelegateHandle ShotFiredHandle;
	FDelegateHandle ReloadFinishedHandle;
	bool bVolleyActive = false;
	bool bPressingTrigger = false;
	/** 누르는 호출 안에서 나간 발의 처리. 누름이 끝나면 적용한다. */
	TOptional<EAfterShot> PendingAfterShot;
	bool bTriggerHeld = false;
	int32 ShotsToFire = 0;
	int32 ShotsFired = 0;
};
