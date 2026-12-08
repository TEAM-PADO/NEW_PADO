// 포함 기능
// - 카르카스 보스 옥토. 보스 공통 기반(인원별 HP·교전 단계·피해 참여·사망·레이드 종료·귀환 초기화)을 상속한다.
// - 레벨에 배치한 보스 구역(BossArena) 참조. 구역 밖 플레이어는 표적이 아니고 구역 밖으로 추격하지 않는다.
// - 시작 위치·방향(대기·귀환 기준), 옥토 전용 설정 DA 참조, 전용 AIController 연결
// - 헤드샷 끔(HeadHitBones 비움)·낙하 피해 끔(bEnableFallDamage)은 BP 설정으로 한다.
// - 감지 시야 기준(GetActorEyesViewPoint): 캡슐 중심 + 설정 눈 높이, 몸 Yaw만. 조준·주시 시점과 분리한다.
// - 공격 공통 틀 컴포넌트(UPDOctoAttackComponent) 보유. 사망·레이드 종료·귀환 초기화 시 진행 중 공격을 정리한다.
// - 2페이즈 컴포넌트(UPDOctoPhaseComponent) 보유. 2페이즈 동안 GetConfig는 2페이즈 배율 설정을 돌려준다.
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "PDOcto.generated.h"

class APDBossArena;
class UPDOctoAttackComponent;
class UPDOctoConfigData;
class UPDOctoPhaseComponent;
class UAnimMontage;

/** 대기 동작 재생 상태(복제). 각 기기가 같은 동작을 같은 서버 시각부터 재생한다. */
USTRUCT()
struct FPDOctoIdleMotionState
{
	GENERATED_BODY()

	/** 설정 IdleMotions의 순번. INDEX_NONE이면 재생하지 않는다. */
	UPROPERTY()
	int8 Index = INDEX_NONE;
	/** 같은 동작을 다시 골랐을 때도 복제되도록 바뀌는 순번. */
	UPROPERTY()
	uint8 Serial = 0;
	UPROPERTY()
	float StartServerTime = 0.0f;
};

UCLASS()
class PADO_API APDOcto : public APDBossCharacterBase
{
	GENERATED_BODY()

public:
	explicit APDOcto(const FObjectInitializer& ObjectInitializer);

	/** 지금 쓰는 설정: 2페이즈면 2페이즈 배율을 적용한 설정, 아니면 설정 DA(비어 있으면 C++ 기본 객체). 호출자는 null을 검사하지 않는다. */
	const UPDOctoConfigData& GetConfig() const;
	/** 배율을 적용하지 않은 설정 DA(비어 있으면 C++ 기본 객체). 페이즈 컴포넌트가 1페이즈 기준값으로 쓴다. */
	const UPDOctoConfigData& GetBaseConfig() const;

	/** 서버: 대기 동작 IdleMotions[Index]를 지금부터 재생한다(모든 기기). 재생 길이(초)를 돌려주고, 없는 순번이면 0. */
	float PlayIdleMotion(int32 Index);
	/** 서버: 대기 동작을 멈춘다(돌아다니기 시작·교전·상태 이탈). */
	void StopIdleMotion();
	/** 보스 구역의 중심·범위(액터 경계). 구역이 없으면 false. */
	bool GetArenaBounds(FVector& OutCenter, FVector& OutExtent) const;

	/** 보스 구역이 지정되지 않았으면 어느 위치도 구역 안으로 보지 않는다(BeginPlay에서 경고). */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Octo")
	bool IsInsideArena(const FVector& Location) const;

	/**
	 * 감지 시야 기준(AI Perception과 공용 감지 컴포넌트가 함께 쓴다). 위치는 캡슐 중심 + 월드 수직 SightEyeHeightOffset,
	 * 방향은 몸 Yaw만(Pitch·Roll 0). 주시로 기운 컨트롤 회전·머리 본·애니메이션을 쓰지 않는다.
	 */
	void GetSightViewPoint(FVector& OutLocation, FRotator& OutRotation) const;
	/** 감지 경로(Perception·LineOfSight·감지 컴포넌트)가 이 값을 읽는다. 조준·주시 시점은 컨트롤러의 GetPlayerViewPoint가 따로 준다. */
	virtual void GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const override;

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Octo")
	FVector GetHomeLocation() const { return HomeLocation; }
	FRotator GetHomeRotation() const { return HomeRotation; }

	/** 공격 공통 틀(단계 진행·판정·복제·동작). */
	UPDOctoAttackComponent* GetAttack() const { return Attack; }
	/** 2페이즈 예약·변신·성장·배율 설정. */
	UPDOctoPhaseComponent* GetPhaseComponent() const { return Phase; }
	/**
	 * 이동 동작(블렌드스페이스)에 넣을 속도 배율. ABP가 지상 속도를 이 값으로 나눠 넣는다.
	 * 1페이즈 1, 2페이즈는 몸 배율(보폭이 커진 만큼 같은 동작이 더 빠른 속도에 맞는다).
	 */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Octo")
	float GetLocomotionSpeedScale() const;
	/**
	 * ABP용 이동 동작 속도: MovingActor(ABP의 소유 액터)의 수평 속도를, 옥토면 이동 동작 배율(GetLocomotionSpeedScale)로 나눈 값.
	 * 옥토가 아니면(에디터 미리보기 등) 수평 속도 그대로, MovingActor가 없으면 0.
	 */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Octo")
	static float GetLocomotionGroundSpeed(const AActor* MovingActor);
	/**
	 * ABP용 상체 비틀기 각도(도, +면 오른쪽): 돌 집기·조준·던진 뒤에 몸 정면에서 조준 방향까지의 Yaw 차이(ThrowAimTwistLimitDegrees로 제한).
	 * 그 밖에는 0. 모든 기기에서 복제된 공격 상태로 계산한다. 옥토가 아니면 0.
	 */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Octo")
	static float GetUpperBodyAimYaw(const AActor* OctoActor);
	/** 옥토 캡슐 표면에서 대상 충돌 원기둥 표면까지의 수평 거리. 추격 정지·근접 범위가 같은 기준을 쓴다. */
	float GetSurfaceDistance2D(const AActor& Other) const;
	/** 이동이 막힘을 공격 컴포넌트에 알린다(돌진 중 벽 충돌 신호). */
	virtual void MoveBlockedBy(const FHitResult& Impact) override;

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDOctoLifecycleTest;
	friend class FPDOctoMeleeTest;
	friend class FPDOctoChargeTest;
	friend class FPDOctoLeapTest;
	friend class FPDOctoThrowTest;
	friend class FPDOctoSelectionTest;
	friend class FPDOctoPhaseTest;
	friend class FPDOctoZombieDropTest;
#endif
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	/** 사망·레이드 종료·귀환 초기화에서 진행 중 공격을 즉시 정리한다. */
	virtual void StopBossActions_Implementation() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Octo")
	TObjectPtr<UPDOctoAttackComponent> Attack;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Octo")
	TObjectPtr<UPDOctoPhaseComponent> Phase;

	/** 레벨에 배치한 보스 구역. 표적 자격·발견·추격의 공간 범위다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="PADO|Boss|Octo")
	TObjectPtr<APDBossArena> Arena;

	/** 옥토 전용 조절 수치. 비우면 C++ 기본값으로 동작한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Octo")
	TObjectPtr<UPDOctoConfigData> Config;

private:
	UFUNCTION()
	void OnRep_IdleMotion();
	/** 복제된 대기 동작 상태대로 재생·정지한다(데디케이티드 서버 제외). */
	void PresentIdleMotion();
	void StopIdleMontage();

	UPROPERTY(ReplicatedUsing=OnRep_IdleMotion)
	FPDOctoIdleMotionState IdleMotion;
	TWeakObjectPtr<UAnimMontage> IdleMontage;
	FTimerHandle IdleMotionStopTimer;

	FVector HomeLocation = FVector::ZeroVector;
	FRotator HomeRotation = FRotator::ZeroRotator;
};
