#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Curves/CurveFloat.h"
#include "PDRangedTacticTypes.h"
#include "PDAIRangedAttackAbility.generated.h"

class APDRangedEnemy;
class APDRangedEnemyController;
class APDWorldItemActor;
class UPDFireActionDefinition;
class UPDHeldItemComponent;
class UPDAIWeaponControlComponent;
class UPDWeaponMagazineComponent;

/** 거리 구간별 연사 리듬. */
USTRUCT(BlueprintType)
struct FPDAIFireCadence
{
	GENERATED_BODY()
	/** 이 거리 이하에 쓴다. 목록은 거리 오름차순이다. */
	UPROPERTY(EditAnywhere, Category="Cadence", meta=(ClampMin="0", Units="cm")) float MaxDistance = 1000.0f;
	/** 한 번에 쏘는 발 수(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Cadence") FIntPoint ShotsPerBurst = FIntPoint(3, 6);
	/** 다음 묶음까지 쉬는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Cadence", meta=(Units="s")) FVector2D PauseSeconds = FVector2D(0.3, 0.8);
	/** 단발 무기의 발 사이 추가 간격(최소~최대). 무기의 최소 발사 간격보다 짧아지지 않는다. */
	UPROPERTY(EditAnywhere, Category="Cadence", meta=(Units="s")) FVector2D SemiAutoGapSeconds = FVector2D(0.12, 0.3);
};

/**
 * 원거리 적의 사격 제어. 서버에서 켜진 채 계속 돌며, 컨트롤러의 사격 지시(FPDRangedFireOrder)를 따른다.
 * - 반응: 표적을 확정한 순간부터 첫 발까지 거리·놀람에 따라 다른 시간이 걸린다. 겨누던 자리로 다시 나오면 짧다.
 * - 조준: 오차가 처음에 크고 표적을 계속 보면 줄어든다. 표적이 움직이거나 내가 움직이거나 맞거나 쏘면(반동) 커진다.
 * - 연사: 거리에 따라 길게 긁기·짧게 끊기·한두 발을 섞고, 오차가 충분히 줄었을 때만 방아쇠를 당긴다.
 * - 재장전: 탄창이 비면 바로, 조용할 때 탄이 적으면 미리 한다.
 * 정해진 준비 시간이나 매 교전 경고사격은 없다.
 */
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

	/** 지금 조준 오차(도). 디버그·시험용. */
	float GetAimErrorDegrees() const { return AimError; }

	/** Enemy가 쓰는 사격 능력 클래스의 아군 사선 여유(기본 사격 능력이 아니면 기본값). */
	static const FPDAllyLineClearance& GetAllyLineClearanceFor(const APDRangedEnemy& Enemy);
	/** Enemy 눈에서 Point로 쏘는 사선 가까이 아군이 있는가(GetAllyLineClearanceFor의 여유). Threat는 아군에서 뺀다. */
	static bool IsAllyInFireLine(const APDRangedEnemy& Enemy, const FVector& Eye, const FVector& Point, const AActor* Threat);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDRangedFireControlTest;
#endif
	void Think();
	void UpdateAim(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, float DeltaSeconds);
	void UpdateTrigger(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller);
	/** 탄창·재장전을 챙긴다. 지금 쏠 수 없으면 true. */
	bool HandleAmmo(APDRangedEnemyController& Controller);
	/** 총을 들어 올렸고 몸이 쏠 곳을 향했는가. 총을 내리고 있으면 든다(그동안은 거짓). */
	bool IsReadyToFire(APDRangedEnemy& Enemy, double Now);
	/** 총을 들어 올린 지 충분하고 몸이 쏠 곳을 향했는가. 아무것도 바꾸지 않는다. */
	bool IsSettledToFire(const APDRangedEnemy& Enemy, double Now) const;
	/** 몸이 쏠 곳(LastAimDirection)을 향했는가. */
	bool IsFacingAim(const APDRangedEnemy& Enemy) const;
	void StartBurst(float Distance, bool bSuppress);
	void Press();
	void Release();
	void HandleLocalShotFired(APDWorldItemActor* Item);
	const UPDFireActionDefinition* GetFireDefinition() const;
	float GetWeaponShotInterval() const;
	const FPDAIFireCadence& GetCadence(float Distance) const;
	float EvalCurve(const FRuntimeFloatCurve& Curve, float Distance, float Fallback) const;

	UPROPERTY(EditDefaultsOnly, Category="AI Test|Timing", meta=(ClampMin="0.02", Units="s"))
	float ThinkIntervalSeconds = 0.05f;

	/** 표적을 확정한 뒤 첫 발까지 걸리는 시간(초). 가로축은 거리(cm). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reaction")
	FRuntimeFloatCurve ReactionSecondsByDistance;
	/** 반응 시간의 무작위 폭(비율). 0.25면 ±25%. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reaction", meta=(ClampMin="0", ClampMax="1"))
	float ReactionRandomness = 0.25f;
	/** 평온하다가(아무 위협도 모르다가) 마주쳤을 때 더하는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reaction", meta=(ClampMin="0", Units="s"))
	float SurpriseReactionSeconds = 0.3f;
	/** 겨누고 기다리던 자리 근처로 나왔을 때의 반응 시간(최소~최대). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reaction", meta=(Units="s"))
	FVector2D AmbushReactionSeconds = FVector2D(0.08, 0.18);
	/** 겨누던 자리에서 이 거리 안이면 '그 자리로 나왔다'로 본다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reaction", meta=(ClampMin="0", Units="cm"))
	float AmbushRadius = 300.0f;
	/** 방금(몇 초 안에) 놓친 표적을 다시 볼 때의 반응 시간 배율. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reaction", meta=(ClampMin="0.05", ClampMax="1"))
	float ReacquireReactionScale = 0.5f;

	/** 새 표적으로 총을 돌린 직후의 조준 오차(도). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", Units="deg"))
	float InitialAimErrorDegrees = 6.0f;
	/** 총을 돌린 각도 1도마다 더하는 오차(도). 크게 휘두를수록 처음이 부정확하다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0"))
	float TurnErrorPerDegree = 0.06f;
	/** 오차가 바닥값으로 줄어드는 시간 상수(초). 작을수록 빨리 정확해진다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0.05", Units="s"))
	float SettleSeconds = 0.6f;
	/** 충분히 겨눈 뒤에도 남는 오차(도). 가로축은 거리(cm). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim")
	FRuntimeFloatCurve AimErrorFloorByDistance;
	/** 내가 400cm/s로 움직일 때 더하는 오차(도). 속도에 비례한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", Units="deg"))
	float SelfMoveErrorDegrees = 3.0f;
	/** 표적이 내 시야에서 초당 1도 움직일 때 더하는 오차(도). */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0"))
	float TargetAngularSpeedErrorScale = 0.12f;
	/** 한 발마다 더하는 오차(도). 길게 긁을수록 흩어진다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", Units="deg"))
	float RecoilErrorPerShot = 0.35f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="1", Units="deg"))
	float MaxAimErrorDegrees = 15.0f;
	/** 이 오차 이하일 때만 방아쇠를 당긴다. 가까울 때(3m)와 멀 때(40m) 값 사이를 거리로 보간한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", Units="deg"))
	float FireErrorThresholdNear = 7.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", Units="deg"))
	float FireErrorThresholdFar = 2.0f;
	/**
	 * 몸(총)이 쏠 곳에서 이 각도 넘게 돌아가 있으면 쏘지 않는다. 총알 방향은 눈에서 조준점으로 정해져 몸 방향과 따로 놀기 때문에,
	 * 이 검사가 없으면 돌아서는 도중이나 다른 쪽을 보며 쏜다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float FireFacingToleranceDegrees = 15.0f;
	/**
	 * 보이는 표적이 이 거리 안이면 막쏘기를 한다: 조준 오차가 기준보다 커도 쏘고(흔들림은 그대로 탄에 실려 많이 빗나간다),
	 * 몸이 PointBlankFacingToleranceDegrees까지만 향해도 쏜다. 바짝 붙어 돌면 정조준을 따라가지 못해 총만 든 채 서 있게 되는 것을 막는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", Units="cm"))
	float PointBlankSnapDistance = 300.0f;
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float PointBlankFacingToleranceDegrees = 40.0f;
	/** 총을 든 자세로 바꾼 뒤 이 시간이 지나야 쏜다(총을 올리는 동작 시간). 쏘려는데 총을 내리고 있으면 스스로 든다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim", meta=(ClampMin="0", Units="s"))
	float RaiseWeaponSeconds = 0.35f;
	/** 제압 사격에서 사선 가까이 아군이 있으면 쏘지 않는다. 제압 사격 행동이 각이 나오는 자리를 찾을 때도 이 값을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Aim")
	FPDAllyLineClearance AllyLineClearance;

	/** 거리 구간별 연사 리듬(거리 오름차순). 마지막 구간은 그보다 먼 거리에도 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cadence")
	TArray<FPDAIFireCadence> Cadences;
	/** 보이지 않는 위협을 제압할 때의 리듬. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Cadence")
	FPDAIFireCadence SuppressCadence;

	/** 조용할 때 이 비율보다 탄이 적으면 미리 재장전한다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reload", meta=(ClampMin="0", ClampMax="1"))
	float TacticalReloadBelowRatio = 0.4f;
	/** 위협을 보지도, 공격받지도 않은 채 이 시간이 지나야 '조용하다'로 본다. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reload", meta=(ClampMin="0", Units="s"))
	float TacticalReloadQuietSeconds = 2.5f;
	/** 재장전 요청이 거부되면 다시 시도하기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="AI Test|Reload", meta=(ClampMin="0.1", Units="s"))
	float ReloadRetrySeconds = 1.0f;

	FTimerHandle ThinkTimer;
	double LastThinkTime = -1.0;
	TWeakObjectPtr<UPDHeldItemComponent> ShotHeldItems;
	TWeakObjectPtr<UPDAIWeaponControlComponent> WeaponControlComponent;
	FDelegateHandle ShotFiredHandle;

	// 조준 상태
	TWeakObjectPtr<AActor> TrackedTarget;
	FVector LastAimDirection = FVector::ForwardVector;
	/** 지금 겨누는 점(보이는 표적의 부위 또는 지시받은 점). */
	FVector LastAimPoint = FVector::ZeroVector;
	FVector LastTargetDirection = FVector::ForwardVector;
	float AimError = 0.0f;
	float WobblePhase = 0.0f;
	float WobbleSpeed = 3.0f;
	double ReactionReadyTime = 0.0;
	bool bHadThreat = false;
	double LastLostTime = -1.0;
	FVector AmbushPoint = FVector::ZeroVector;
	double LastAmbushTime = -1.0;
	/** 총을 든 자세가 된 시각. 내리고 있으면 -1. */
	double AimingSince = -1.0;

	// 방아쇠 상태
	bool bTriggerHeld = false;
	bool bPressingTrigger = false;
	bool bReleaseAfterPress = false;
	int32 BurstShotsRemaining = 0;
	double NextBurstTime = 0.0;
	double NextSemiShotTime = 0.0;
	bool bSemiAuto = false;
	/** 이번 판단에서 IsFacingAim이 쓰는 허용 각(평소 FireFacingToleranceDegrees, 막쏘기 거리면 PointBlankFacingToleranceDegrees). */
	float ActiveFacingToleranceDegrees = 15.0f;
	double NextReloadTryTime = 0.0;
};
