// 포함 기능
// - 기존 보스 공통 기반의 체력·피해 참여·사망 처리 상속
// - BigOne 전용 AIController 연결
// - 레벨에 배치한 활동 구역 참조와 중앙 복귀 위치
// - 첫 유효 피격 기상과 복귀 중 피격 시 전투 재개
// - 표적 거리에 따른 공격 패턴 선택(부채꼴·도약)과 패턴별 재사용 대기
// - 전방 부채꼴 공격의 방향 고정·예고·범위와 벽 검사·피해
// - 도약 내려찍기의 착지점 고정·사전 검사·서버 주도 비행·착지 판정·피해·중단 처리
// - 도약 중·착지 후 플레이어와 겹치는 동안 Pawn 충돌 완화와 복제
// - 공격 상태 복제와 BP 예고 표시 이벤트
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "PADO/AI/Boss/BigOne/Struct/PDBigOneAttackState.h"
#include "PDBigOne.generated.h"

class APDBossArena;
class APDCharacterBase;
struct FGameplayEffectSpec;

UCLASS()
class PADO_API APDBigOne : public APDBossCharacterBase
{
	GENERATED_BODY()

public:
	explicit APDBigOne(const FObjectInitializer& ObjectInitializer);
	virtual void Tick(float DeltaSeconds) override;
	virtual void Landed(const FHitResult& Hit) override;

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Arena")
	bool IsInsideArena(const FVector& Location) const;

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Arena")
	FVector GetHomeLocation() const { return HomeLocation; }

	float GetHomeAcceptanceRadius() const { return HomeAcceptanceRadius; }

	/**
	 * 서버에서 현재 표적으로 시작할 수 있는 공격이 있는지 확인한다. 보이는 활동 가능 표적인지는 호출자가 확인한다.
	 * 도약의 착지점·경로 검사가 실패하면 도약 검사만 일정 시간 제한한다.
	 */
	bool CanStartAttack(const AActor* Target);

	/** 서버에서 공격 패턴을 고르고 방향·목표를 고정한 뒤 예고를 시작한다. 시작하지 못하면 false. */
	bool StartAttack(AActor* Target);

	/** 예고·실행이 진행 중이다. 도약 중단 후 지면에 내려오기 전까지 포함하고, 회복 시간은 포함하지 않는다. */
	bool IsAttacking() const { return AttackState.Pattern != EPDBigOneAttackPattern::None || bWaitingForAbortLanding; }

	/** 마지막으로 끝난 공격의 회복 시간. StateTree가 공격 종료 후 기다린다. */
	float GetLastAttackRecoverySeconds() const { return LastAttackRecoverySeconds; }

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Attack")
	const FPDBigOneAttackState& GetAttackState() const { return AttackState; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	/** 사망·레이드 종료·중앙 도착 초기화 때 공격·예고·재사용 대기를 정리한다. */
	virtual void StopBossActions_Implementation() override;

	/** 서버와 클라이언트에서 호출된다. Pattern이 None이 아니면 예고를 표시하고, None이면 제거한다. */
	UFUNCTION(BlueprintImplementableEvent, Category="PADO|Boss|Attack")
	void BP_AttackStateChanged(const FPDBigOneAttackState& NewState);

	/** 레벨에 배치한 활동 구역을 보스 인스턴스마다 지정한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="PADO|Boss|Arena")
	TObjectPtr<APDBossArena> Arena;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Arena", meta=(ClampMin="10.0"))
	float HomeAcceptanceRadius = 150.0f;

	/** 보스 캡슐 표면부터 플레이어 캡슐 표면까지의 수평 사거리. 예고 표시도 이 값을 사용한다. 이 거리를 넘으면 도약 거리다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeRange = 800.0f;
	/** 고정 방향 기준 전체 각도. 예고 표시도 이 값을 사용한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0", ClampMax="360.0"))
	float ConeAngleDegrees = 100.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeDamage = 25.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeTelegraphSeconds = 1.2f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeRecoverySeconds = 2.0f;
	/** 실행 시작부터 계산한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeCooldownSeconds = 4.0f;

	/** 보스 캡슐 표면부터 플레이어 캡슐 표면까지의 최대 수평 거리. ConeRange 초과부터 이 거리까지 도약을 고른다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapMaxRange = 3000.0f;
	/** 착지점 중심부터 플레이어 캡슐 표면까지의 피해 반경. 예고 표시도 이 값을 사용한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapRadius = 600.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapDamage = 40.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapTelegraphSeconds = 2.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.1"))
	float LeapFlightSeconds = 1.5f;
	/** 시작점과 착지점을 잇는 직선 위로 올라가는 포물선 최고 높이. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapArcHeight = 600.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapRecoverySeconds = 3.0f;
	/** 비행 시작부터 계산한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapCooldownSeconds = 14.0f;
	/** 실행 전 중단·비행 중 중단 후 다음 행동까지 기다리는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapFailedRecoverySeconds = 1.0f;
	/** 착지점·경로 검사 실패나 이동 실패 후 도약을 다시 검사하지 않는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapRetryBlockSeconds = 2.0f;
	/** 비행 종료 시 착지 성공으로 인정하는 고정 착지점과의 수평 거리. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapLandingTolerance = 50.0f;
	/** 착지 피해를 받는 플레이어 발 높이와 착지점 높이의 최대 차이. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="0.0"))
	float LeapDamageHeightTolerance = 200.0f;
	/** 착지점이 NavMesh와 가까운지 확인하는 투영 범위. 투영한 위치로 착지점을 옮기지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap")
	FVector LeapNavMeshQueryExtent = FVector(100.0f, 100.0f, 150.0f);
	/** 예정 포물선 경로를 나눠 검사하는 구간 수. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Leap", meta=(ClampMin="1"))
	int32 LeapPathCheckSegments = 10;

private:
	// --- 공통: 피격 기상, 공격 선택·시작·종료·상태, 공통 판정 (PDBigOne.cpp) ---
	void HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser,
		const FGameplayEffectSpec& EffectSpec, float Damage, float OldHealth, float NewHealth);
	float GetSurfaceDistance2D(const AActor* Target) const;
	EPDBigOneAttackPattern SelectAttack(const AActor* Target, FVector& OutLeapGoal);
	void BeginTelegraph(EPDBigOneAttackPattern Pattern, const FVector& FacingPoint, const FVector& LockedGoal, float TelegraphSeconds);
	void FinishAttack(float RecoverySeconds);
	void SetAttackState(EPDBigOneAttackPattern Pattern, EPDBigOneAttackPhase Phase, const FVector& LockedDirection, const FVector& LockedGoal);
	UFUNCTION()
	void OnRep_AttackState();
	/** 이동 충돌 검사에 쓸 보스 캡슐의 채널·응답. 플레이어 Pawn만 장애물에서 제외하고 다른 Pawn은 장애물로 본다. */
	void GetObstacleQuery(ECollisionChannel& OutChannel, FCollisionQueryParams& OutParams, FCollisionResponseParams& OutResponses) const;
	void GatherDamageCandidates(TArray<APDCharacterBase*>& OutCandidates, TArray<AActor*>& OutIgnoredActors) const;
	bool HasClearLine(const FVector& Start, const AActor* Target, const TArray<AActor*>& IgnoredActors) const;

	// --- 전방 부채꼴 (PDBigOne.cpp) ---
	void ExecuteCone();
	void ApplyConeDamage();

	// --- 도약 내려찍기 (PDBigOneLeap.cpp) ---
	bool FindGroundBelow(const AActor* Target, FVector& OutGround) const;
	bool IsLeapGoalValid(const FVector& Goal) const;
	bool HasClearLeapPath(const FVector& StartCenter, const FVector& Goal) const;
	FVector GetLeapArcPoint(float Alpha) const;
	void ExecuteLeap();
	void UpdateLeapFlight(float DeltaSeconds);
	void CompleteLeapLanding();
	void AbortLeapInFlight();
	void ApplyLeapDamage();

	// --- Pawn 겹침 완화 (PDBigOnePawnOverlap.cpp) ---
	void SetPawnOverlapGrace(bool bEnable);
	void ApplyPawnCollisionResponse();
	/** 겹친 플레이어가 모두 빠져나갈 때까지 주기적으로 확인한 뒤 원래 응답으로 복구한다. */
	void BeginPawnOverlapGraceCheck();
	void CheckPawnOverlapGrace();
	/** 겹침 확인 타이머를 정리하고 원래 Pawn 응답으로 되돌린다. */
	void EndPawnOverlapGrace();
	bool IsOverlappingAnyPlayer() const;
	UFUNCTION()
	void OnRep_PawnOverlapGrace();

	UPROPERTY(ReplicatedUsing=OnRep_AttackState, VisibleInstanceOnly, Category="PADO|Boss|Attack")
	FPDBigOneAttackState AttackState;

	/** 참이면 보스 캡슐이 Pawn과 겹침만 하고 막지 않는다. 클라이언트도 같은 응답을 쓰도록 복제한다. */
	UPROPERTY(ReplicatedUsing=OnRep_PawnOverlapGrace, VisibleInstanceOnly, Category="PADO|Boss|Attack")
	bool bPawnOverlapGrace = false;

	FVector HomeLocation = FVector::ZeroVector;
	FDelegateHandle DamagedHandle;
	FTimerHandle AttackTimer;
	FTimerHandle OverlapGraceTimer;
	float NextConeTime = 0.0f;
	float NextLeapTime = 0.0f;
	float NextLeapRetryTime = 0.0f;
	float LastAttackRecoverySeconds = 0.0f;

	FVector LeapStartCenter = FVector::ZeroVector;
	float LeapElapsed = 0.0f;
	bool bLeapFlying = false;
	bool bWaitingForAbortLanding = false;
	TEnumAsByte<ECollisionResponse> DefaultPawnResponse = ECR_Block;
};
