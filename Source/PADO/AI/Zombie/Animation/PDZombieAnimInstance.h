// 포함 기능
// - 좀비 애님 BP(ABP_Zombie)의 부모: 이동 블렌드스페이스·공격 슬롯 위에 얹는 절차적 보정 값을 매 프레임 계산한다
//   바라보기(표적·단서 쪽으로 윗가슴·머리), 회전 기울기, 피격 튕김(스프링), 발 지면 맞춤(발밑 추적 → ik_foot·골반 보정)
// - 값은 모두 컴포넌트 공간 가산 회전·이동이라 그래프의 Modify Bone·Leg IK가 그대로 쓴다
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "PDZombieAnimInstance.generated.h"

class APDZombie;

UCLASS()
class PADO_API UPDZombieAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** 회전 속도(도/초, 오른쪽 +)와 이동 속도 비율로 기울기 각도(오른쪽 +)를 구한다. MaxDegrees로 제한. */
	static float ComputeLeanDegrees(float YawRateDegreesPerSecond, float SpeedRatio, float MaxDegrees, float DegreesPerYawRate);
	/** Up을 Toward 쪽으로 Degrees만큼 기울이는 월드 회전. 음수면 반대쪽. */
	static FQuat MakeTilt(const FVector& Up, const FVector& Toward, float Degrees);
	/** 몸 방향 기준 표적까지의 좌우·위아래 각도. 좌우가 GiveUpYaw보다 크면(등 뒤) false. 각도는 Max로 제한. */
	static bool ComputeLookAngles(const FRotator& BodyRotation, const FVector& From, const FVector& Target,
		float MaxYaw, float MaxPitch, float GiveUpYaw, float& OutYaw, float& OutPitch);
	/** 감쇠 스프링 한 단계(피격 튕김). 각도·각속도는 수평 방향 벡터(도, 도/초). */
	static void StepHitSpring(FVector2D& Angle, FVector2D& Velocity, float Stiffness, float DampingRatio, float DeltaSeconds);
	/** 월드 공간 회전을 메시 컴포넌트 공간 회전으로 바꾼다(Modify Bone 컴포넌트 공간 가산용). */
	static FQuat ToComponentSpace(const FQuat& WorldDelta, const FQuat& ComponentRotation);

protected:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	// 그래프가 읽는 값(컴포넌트 공간 가산)
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	FRotator LeanRotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	FRotator HitChestRotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	FRotator HitHeadRotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	FRotator LookSpineRotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	FRotator LookHeadRotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	FVector FootOffsetL = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	FVector FootOffsetR = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	FVector PelvisOffset = FVector::ZeroVector;
	/** 상체 Walk Slow 비율(0 = 대기, 1 = 걷기). 하체는 속도별 이동 동작, 상체는 움직이는 동안 늘 고정 빠르기 Walk Slow. */
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	float UpperWalkAlpha = 0.0f;

	// 상체 걷기
	/** 이 이동 속도에서 상체가 완전히 Walk Slow가 된다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|UpperBody", meta=(ClampMin="1.0", Units="cm/s"))
	float UpperWalkFullSpeed = 40.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|UpperBody", meta=(ClampMin="0.1"))
	float UpperWalkBlendSpeed = 6.0f;
	/** 현장 수색 중 대기 자세에 섞는 팔 동작의 비율. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|UpperBody", meta=(ClampMin="0.0", ClampMax="1.0"))
	float SearchUpperWalkAlpha = 0.25f;
	/**
	 * ABP 상체 걷기에서 고정 빠르기 Walk Slow를 고르는 값(1 = 고정 빠르기, 0 = 다리 박자 맞춤). 항상 1이다.
	 * 박자 맞춤은 팩 마커와 우리 마커가 발마다 겹쳐 팔 위치가 튀어(손 초당 400~900cm) 쓰지 않는다.
	 */
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	float UpperFreeAlpha = 1.0f;
	/**
	 * 제자리에서 돌 때 다리에 넣는 걸음 속도(cm/s). ABP가 이동 속도와 이 값 중 큰 쪽을 이동 블렌드스페이스에 넣는다.
	 * 걷지 않고 몸만 돌면 다리가 대기 자세라 발이 바닥을 쓸며 돈다. 도는 동안 걷기 동작을 제자리에서 재생해 발을 뗐다 딛게 한다.
	 */
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	float TurnStepSpeed = 0.0f;
	/** 이보다 느린 회전은 제자리걸음을 하지 않는다(작은 방향 보정). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|TurnStep", meta=(ClampMin="0.0"))
	float TurnStepMinYawRate = 20.0f;
	/** 회전 속도 1도/초당 걸음 속도(cm/s). 0.5면 초당 130도로 돌 때 65(걷기 동작 원래 속도 근처). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|TurnStep", meta=(ClampMin="0.0"))
	float TurnStepSpeedPerYawRate = 0.5f;
	/** 제자리걸음 속도 상한. 걷기 동작 범위를 넘으면 조깅이 섞여 제자리에서 뛰는 것처럼 보인다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|TurnStep", meta=(ClampMin="0.0", Units="cm/s"))
	float TurnStepMaxSpeed = 70.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|TurnStep", meta=(ClampMin="0.1"))
	float TurnStepInterpSpeed = 8.0f;

public:
	/** 제자리 회전 중 걸음 속도: 걷는 중이거나 회전이 느리면 0, 아니면 회전 속도에 비례(상한까지). */
	static float ComputeTurnStepSpeed(float YawRateDegreesPerSecond, float MoveSpeed, float MinYawRate, float SpeedPerYawRate, float MaxSpeed);

protected:
	/** 상체 공격 동작을 좌우 반전한다(ABP UpperBody 슬롯 뒤 Mirror 노드, MDT_Zombie). */
	UPROPERTY(BlueprintReadOnly, Category="PADO|Zombie|Animation")
	bool bMirrorAttack = false;
	/** 이 시간 넘게 멈춰 있어야 상체가 대기 동작으로 돌아간다(수색 지점마다 잠깐 서는 것으로는 바뀌지 않게). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|UpperBody", meta=(Units="s"))
	float UpperStopHoldSeconds = 0.4f;

public:
	/**
	 * 걸쇠(켜짐/꺼짐) 갱신: 값이 On 이상이면 바로 켜고, Off 아래로 Hold초 넘게 머물러야 끈다. 그 사이는 그대로 둔다.
	 * 수색처럼 잠깐씩 느려지는 동작에서 상체 동작이 자꾸 바뀌지 않게 한다.
	 */
	static void UpdateLatch(bool& bLatch, float& BelowSeconds, float Value, float OnValue, float OffValue, float HoldSeconds, float DeltaSeconds);
	/**
	 * 공격 반전 여부: 공격 중이면 그 공격의 값, 공격이 끝나도 몽타주가 풀릴 때까지는 그대로(중간에 뒤집혀 팔이 튀지 않게), 다 풀리면 끈다.
	 */
	static bool ResolveMirrorAttack(bool bCurrent, bool bAttacking, bool bAttackMirrored, bool bMontagePlaying);

protected:

	// 바라보기
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Look", meta=(Units="deg"))
	float LookMaxYawDegrees = 70.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Look", meta=(Units="deg"))
	float LookMaxPitchDegrees = 35.0f;
	/** 이보다 등 뒤에 있으면 고개를 돌리지 않는다(몸이 먼저 돈다). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Look", meta=(Units="deg"))
	float LookGiveUpYawDegrees = 120.0f;
	/** 윗가슴이 맡는 비율. 나머지는 머리. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Look", meta=(ClampMin="0.0", ClampMax="1.0"))
	float LookSpineShare = 0.3f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Look", meta=(ClampMin="0.1"))
	float LookInterpSpeed = 5.0f;

	// 기울기
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Lean", meta=(Units="deg"))
	float LeanMaxDegrees = 10.0f;
	/** 회전 속도 1도/초당 기울기(도). 0.05면 초당 200도로 돌 때 10도. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Lean")
	float LeanDegreesPerYawRate = 0.05f;
	/** 이 이동 속도에서 기울기가 최대가 된다(제자리 회전은 기울지 않음). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Lean", meta=(Units="cm/s"))
	float LeanFullSpeed = 400.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Lean", meta=(ClampMin="0.1"))
	float LeanInterpSpeed = 4.0f;
	/** 회전 속도를 이 시간(초)에 걸쳐 고르게 해 경로 보정의 잔떨림이 상체 흔들림이 되지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Lean", meta=(ClampMin="0.01", Units="s"))
	float LeanYawRateSmoothingSeconds = 0.25f;
	/** 이보다 느린 회전(경로를 따라가며 생기는 작은 방향 보정)은 기울지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Lean")
	float LeanYawRateDeadZone = 40.0f;

	// 피격 튕김
	/** 한 번 맞을 때 더하는 각속도(도/초). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Hit")
	float HitKickDegreesPerSecond = 260.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Hit")
	float HitStiffness = 180.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Hit", meta=(ClampMin="0.05", ClampMax="2.0"))
	float HitDampingRatio = 0.45f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Hit", meta=(Units="deg"))
	float HitMaxDegrees = 20.0f;
	/** 머리가 받는 비율(윗가슴은 전부). */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Hit", meta=(ClampMin="0.0", ClampMax="1.0"))
	float HitHeadShare = 0.5f;
	/**
	 * 이보다 오래된 피격(크게 늦은 복제·멈춤)은 연출하지 않는다. 처음 보는 좀비의 예전 피격은 순번으로 이미 거른다.
	 * 멀거나 화면 밖 좀비는 애니메이션 갱신 간격이 길어(URO) 짧게 두면 피격을 놓친다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Hit", meta=(Units="s"))
	float HitMaxAgeSeconds = 2.0f;

	// 발 지면 맞춤
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Foot")
	FName FootBoneL = TEXT("foot_l");
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Foot")
	FName FootBoneR = TEXT("foot_r");
	/** 발밑 추적 시작(발바닥 기준 위)·끝(아래) 높이. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Foot", meta=(Units="cm"))
	float FootTraceUp = 50.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Foot", meta=(Units="cm"))
	float FootTraceDown = 75.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Foot", meta=(Units="cm"))
	float FootMaxOffset = 45.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Foot", meta=(ClampMin="0.1"))
	float FootInterpSpeed = 15.0f;
	/** 이 LOD보다 멀면(값이 크면) 발 추적을 하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Animation|Foot")
	int32 FootMaxLOD = 1;

private:
	void UpdateLook(const APDZombie& Zombie, const FQuat& ComponentRotation, float DeltaSeconds);
	/** RawDeltaSeconds는 실제 지난 시간(멀리서 갱신 간격이 길어져도 회전 속도를 바르게 잰다). */
	void UpdateLean(const APDZombie& Zombie, const FQuat& ComponentRotation, float DeltaSeconds, float RawDeltaSeconds);
	void UpdateHit(const APDZombie& Zombie, const FQuat& ComponentRotation, float DeltaSeconds);
	void UpdateFeet(const APDZombie& Zombie, const FQuat& ComponentRotation, float DeltaSeconds);
	/** 발밑 지면 높이(발바닥 기준, cm). 지면이 없으면 0. */
	float TraceFootGround(const APDZombie& Zombie, FName FootBone, float SoleZ) const;

	TWeakObjectPtr<APDZombie> Zombie;
	float PreviousYaw = 0.0f;
	bool bHasPreviousYaw = false;
	float LeanDegrees = 0.0f;
	float SmoothedYawRate = 0.0f;
	/** 이번 프레임의 몸 회전 속도(도/초, 고르지 않은 값). UpdateLean이 잰다. */
	float RawYawRate = 0.0f;
	bool bUpperMoving = false;
	float UpperStoppedSeconds = 0.0f;
	FRotator LookAngles = FRotator::ZeroRotator;
	float LookAlpha = 0.0f;
	FVector2D HitAngle = FVector2D::ZeroVector;
	FVector2D HitVelocity = FVector2D::ZeroVector;
	uint8 LastHitSequence = 0;
	bool bHasHitSequence = false;
	float FootGroundL = 0.0f;
	float FootGroundR = 0.0f;
	float PelvisGround = 0.0f;
};
