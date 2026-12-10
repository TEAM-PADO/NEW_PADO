// 포함 기능
// - 옥토 공격 공통 틀: 전조 → 목표 고정 → 실행(타격 순서) → 회복. 단계 진행과 타이머는 이 컴포넌트 한 곳에서 맡는다.
//   StateTree 태스크는 시작·완료 확인·이탈 시 취소만 한다.
// - 판정은 서버 시각(서버 타이머)으로 한다. 동작은 복제된 단계·시작 서버 시각으로 맞춰 재생하고 판정에 관여하지 않는다.
//   전조 동작은 늦춰 재생하고, 연타의 다음 동작은 원래 속도로 늦게 시작해 이전 동작의 팔로스루와 섞는다.
//   타격 FX도 같은 시각으로 각 기기가 띄운다(일반 타격: 휘두른 손, 마무리: 판정 원의 중심·테두리 바닥).
// - 타격별 피격 기록(같은 타격이 한 대상에게 두 번 적용되지 않음), 피해는 공용 UPDGE_Damage::ApplyDamage, 넉백은 공용 넉백 컴포넌트.
// - 시작한 공격은 끝까지 한다. 고정 시점에 표적이 사라졌으면 몸이 보는 방향으로 고정한다. 사망·레이드 종료·상태 이탈만 즉시 정리한다.
// - 근접(1·2타 일반 부채꼴, 마무리 옥토 앞 원형·넉백)과 돌진(코드 이동 구르기·구간 Sweep 피해·벽/경계/정상 종료)이 같은 단계·복제 위에 있다.
//   돌진 정상 종료 뒤에는 연계 대상을 예약해 다음 근접을 짧은 전조의 연계 근접으로 시작한다.
// - 도약(포물선 코드 이동·착지 범위 피해와 넉백·실패 낙하)도 같은 틀 위에 있다. 착지 뒤 연계는 없다.
// - 돌 투척(내려찍기로 인원별 돌 N개 솟음 → 돌마다 집기·조준·포물선 투척 → 꽂힌 지점 범위 피해·넉백)도 같은 틀 위에 있다. 돌은 APDOctoRock(복제)이다.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "UObject/ObjectKey.h"
#include "PDOctoAttackTypes.h"
#include "PDOctoAttackComponent.generated.h"

class APDCharacterBase;
class APDOcto;
class UAnimInstance;
class UAnimMontage;
class UFXSystemAsset;
class UFXSystemComponent;
class APDOctoRock;
class APDOctoZombieDropPoint;
class APDZombie;
class UAnimSequence;
class UPDOctoConfigData;

UCLASS(ClassGroup=(PADO), meta=(BlueprintSpawnableComponent))
class PADO_API UPDOctoAttackComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDOctoAttackComponent();

	/** 근접 한 번의 타격 수(일반 2 + 마무리 1). */
	static constexpr int32 MeleeStrikeCount = 3;

	bool IsAttacking() const { return State.Phase != EPDOctoAttackPhase::None; }
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Octo")
	const FPDOctoAttackState& GetAttackState() const { return State; }
	/** 마지막으로 끝난 공격의 결과(서버). 태스크가 성공·실패를 고른다. */
	EPDOctoAttackResult GetLastResult() const { return LastResult; }
	/** 마지막으로 끝난 공격의 종류(서버, 패턴 선택의 연속 금지용). 끝난 공격이 없으면 None. */
	EPDOctoAttackType GetLastAttackType() const { return LastAttackType; }
	/** 마지막 공격이 끝난 월드 시각(서버, 공격 사이 휴식용). 끝난 공격이 없으면 음수. */
	float GetLastAttackEndTime() const { return LastAttackEndTime; }

	/**
	 * 근접 시작 조건(서버, 가벼운 검사만): 공격 중이 아니고 재사용 대기가 끝났고,
	 * 표적이 시작 거리 안이며 세로 범위가 겹친다. 표적 자격(구역·기절)은 호출자가, 가림 검사는 타격 판정에서 한다.
	 */
	bool CanStartMelee(const AActor* Target) const;
	/** 근접을 시작한다(서버). 이동을 멈추고 몸 회전을 이 컴포넌트가 맡는다. 연계가 예약돼 있으면 그 대상에게 연계 근접을 시작한다. */
	bool StartMelee(AActor* Target);

	/**
	 * 돌진 시작 조건(서버): 공격 중이 아니고 돌진 재사용 대기가 끝났고, 표적이 돌진 거리 구간 안이며
	 * 지금 위치에서 표적까지 직선으로 굴러갈 수 있다(경로 검사는 ChargePathCheckIntervalSeconds마다 한 번).
	 */
	bool CanStartCharge(const AActor* Target) const;
	/** 돌진을 시작한다(서버). 전조 동안 표적 쪽으로 돌고, 고정 뒤 ChargeDistance만큼 고정 방향으로 구른다. */
	bool StartCharge(AActor* Target);
	/** 마지막 돌진이 끝난 방식. */
	EPDOctoChargeEnd GetLastChargeEnd() const { return LastChargeEnd; }
	/**
	 * 돌진 정상 종료 뒤 호출한다. 종료 지점 기준 근접 거리·몸 정면 각도 안의 활동 가능한 플레이어 중 가장 가까운 대상을
	 * 연계 대상으로 예약한다(원래 돌진 표적이 아니어도 된다). 예약되면 다음 StartMelee가 연계 근접이 된다.
	 */
	bool PrepareCombo();
	AActor* GetPendingComboTarget() const { return PendingComboTarget.Get(); }
	/**
	 * 도약 시작 조건(서버): 공격 중이 아니고 도약 재사용 대기가 끝났고 지상이며, 표적이 도약 거리 구간 안이거나
	 * (설정이 켜져 있으면) 돌진 거리 구간 안인데 돌진 직선 경로가 막혀 있다. 그리고 표적 발밑에 유효한 착지점이 있다
	 * (착지점 검사는 LeapGoalCheckIntervalSeconds마다 한 번).
	 */
	bool CanStartLeap(const AActor* Target) const;
	/** 도약을 시작한다(서버). 전조 동안 표적 쪽으로 돌며 착지점을 따라가고, 고정 뒤 그 착지점으로 날아간다. */
	bool StartLeap(AActor* Target);
	/** 마지막 도약이 끝난 방식. */
	EPDOctoLeapEnd GetLastLeapEnd() const { return LastLeapEnd; }
	/** 돌 집기(돌 쪽)·조준·던진 뒤: 몸 정면에서 그 방향까지의 Yaw 차이(도, 비틀기 한계로 제한). 그 밖에는 0. 모든 기기에서 쓴다(ABP 상체 비틀기). */
	float GetThrowAimYaw() const;

	/**
	 * 돌 투척 시작 조건(서버): 공격 중이 아니고 투척 재사용 대기가 끝났고 지상이며, 표적이 투척 거리 구간 안이고
	 * 손 높이에서 표적 발밑까지 포물선이 막히지 않았고(일정 간격 검사), 솟게 할 돌이 1개 이상이다.
	 */
	bool CanStartThrow(const AActor* Target) const;
	/** 돌 투척을 시작한다(서버). 내려찍기 → 돌 솟음 → 돌마다 집기·조준·던짐 → 회복. */
	bool StartThrow(AActor* Target);
	/** 레이드 시작 인원별 솟는 돌 개수(DA). */
	int32 GetRockCount() const;
	/** 돌이 꽂혔다(서버, 돌이 부름). 꽂힌 지점 원형 범위의 플레이어에게 피해·넉백 1회. 적용한 대상 수를 돌려준다. */
	int32 HandleRockImpact(const AActor& Rock, const FVector& Center, TArray<AActor*>* OutHitActors = nullptr);
	/** 바닥·손·비행·꽂힌 돌을 모두 FX와 함께 없앤다(사망·레이드 종료·귀환 초기화·상태 이탈·페이즈 전환). */
	void ClearRocks();

	/**
	 * 천장 좀비 낙하를 시작한다(서버, 돌 투척 내려찍는 순간). 구역 안 낙하 지점을 골라 예고 FX를 띄우고, 예고 시간 뒤 좀비를 떨어뜨린다.
	 * 떨어뜨리기로 한 수(상한 적용)를 돌려준다. 좀비 클래스·낙하 지점이 없으면 0.
	 */
	int32 BeginZombieDrop();
	/** 레이드 시작 인원별 한 번에 떨어뜨리는 좀비 수(DA). */
	int32 GetZombieDropCount() const;
	/** 살아 있는 낙하 좀비 수 + 예고 중인 수. 동시 상한에 쓴다. */
	int32 GetActiveDroppedZombieCount() const;
	/**
	 * 천장 좀비 낙하 정리(서버, 보스 정지). 예고 중인 낙하는 언제나 취소한다(정지 뒤 좀비가 생기지 않게).
	 * bKillDropped면 이미 떨어진 좀비도 살아 있는 것은 즉시 사망 처리한다(옥토 사망, O6). 처치 기록은 남기지 않는다.
	 */
	void ClearZombieDrop(bool bKillDropped);
	/**
	 * 공중에 좀비 하나를 만들어 낙하를 시작한다(서버). 캡슐 위쪽이 TopLocation에 온다. 방해 역할로 Target을 쫓는다.
	 * 일어서기·비행 동작은 UPDZombieThrownComponent::StartFall로 넘긴다. 최대 체력은 수치 에셋 값에 HealthScale을 곱한다. 만들지 못하면 nullptr. 시험 명령도 쓴다.
	 */
	static APDZombie* SpawnFallingZombie(UWorld& World, TSubclassOf<APDZombie> ZombieClass, const FVector& TopLocation, float Yaw, AActor* Target,
		UAnimSequence* GetUpAnimation, float GetUpPlayRate, UAnimSequence* FlightAnimation, float HealthScale = 1.0f);

	/** 2페이즈 변신을 공격 틀의 한 단계로 시작한다(서버, 페이즈 컴포넌트가 부른다). 변신 시간 동안 Windup 한 단계, 끝나면 Completed. 표적·판정 없음. */
	bool StartTransform();
	/** 변신 중 플레이어 겹침 허용(true) / 겹친 플레이어가 빠지면 복원(false). */
	void SetTransformOverlapGrace(bool bEnable);
	/** 이 캡슐(중심·반경·반 높이)이 옥토 이동 기준(플레이어 제외) 장애물에 막힌다. 변신 성장 자리 검사용. */
	bool IsCapsuleBlocked(const FVector& Center, float Radius, float HalfHeight) const;

	/** 캐릭터 이동이 막혔다(APDOcto::MoveBlockedBy가 전달). 돌진 중 벽 충돌 신호로 쓴다. */
	void NotifyMoveBlocked(const FHitResult& Impact);
	/** 공격을 즉시 정리한다(서버: 사망·레이드 종료·귀환 초기화·StateTree 상태 이탈). 결과는 Cancelled다. */
	void CancelAttack();

	/** 공격 시작부터 StrikeIndex번째 타격 판정까지의 시간(설정 기준). */
	float GetMeleeStrikeTime(int32 StrikeIndex) const;
	/** 휘두르는 순간이 구간 끝에 오도록 하는 재생 시작 지점·속도. 구간이 짧으면 앞부분을 건너뛰고, 길면 느리게 재생한다. */
	static void GetAnimTiming(const FPDOctoMeleeAnim& Anim, float SegmentSeconds, float& OutStartSeconds, float& OutPlayRate);
	/**
	 * 연타의 다음 동작(원래 속도): 구간 시작 후 OutDelay 뒤에 OutStartSeconds부터 재생하면 휘두르는 순간이 구간 끝에 온다.
	 * 그동안 이전 동작은 팔로스루를 이어 간다. 구간이 짧으면 앞부분을 건너뛴다. ElapsedSeconds는 구간 시작 후 흐른 시간이다.
	 */
	static void GetChainedAnimTiming(const FPDOctoMeleeAnim& Anim, float SegmentSeconds, float ElapsedSeconds, float& OutDelay, float& OutStartSeconds);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDOctoMeleeTest;
	friend class FPDOctoChargeTest;
	friend class FPDOctoLeapTest;
	friend class FPDOctoThrowTest;
	friend class FPDOctoSelectionTest;
	friend class FPDOctoPhaseTest;
	friend class FPDOctoZombieDropTest;
#endif
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	APDOcto* GetOcto() const;
	const UPDOctoConfigData& GetConfig() const;
	float GetServerTime() const;

	/** 단계를 바꾸고 이 기기의 동작을 맞춘다(서버 자신의 화면 포함). */
	void SetPhase(EPDOctoAttackPhase Phase, uint8 Step);
	/** 공격 공통 시작: 상태 초기화·이동 정지·몸 회전 인수·전조 단계와 전조·고정 타이머. */
	void BeginAttack(EPDOctoAttackType Type, AActor* Target, float WindupSeconds, float LockSeconds);
	/** 근접 공통 시작(일반·연계). */
	bool BeginMelee(AActor* Target, bool bCombo);
	/** 고정 시점: 표적이 유효하면 그 방향으로, 사라졌으면 몸이 보는 방향으로 굳힌다. 취소하지 않는다. */
	void LockTarget();
	/** 현재 단계가 끝났다. 전조·실행은 해당 타격을 판정하고 다음 단계로, 회복은 공격을 끝낸다. */
	void AdvancePhase();
	void Finish(EPDOctoAttackResult Result);

	/** StrikeIndex번째 타격을 판정해 피해·넉백을 적용한다. 이번 타격에 이미 맞은 대상은 건너뛴다. 적용한 대상 수를 돌려준다. */
	int32 ApplyMeleeStrike(int32 StrikeIndex);
	/** 고정한 수평 방향(없으면 몸 정면). 판정·넉백·FX가 같은 값을 쓴다. */
	FVector GetStrikeDirection() const;
	/** 마무리 원 중심(옥토 캡슐 중심 높이). 옥토와 중심 사이에 벽이 있으면 벽 앞까지 당긴다. 판정과 FX가 같은 값을 쓴다. */
	FVector GetFinisherCenter() const;
	/** 1·2타: 고정 방향 기준 부채꼴·표면 거리·세로 겹침·옥토에서의 가림. */
	bool IsInNormalStrikeArea(const AActor& Candidate) const;
	/** 마무리: 대상 캡슐이 원에 닿음·세로 겹침·원 중심에서의 가림. */
	bool IsInFinisherArea(const AActor& Candidate, const FVector& Center) const;
	/** 콘솔 PADO.Octo.DebugStrikes 1이면 판정 범위를 서버 월드에 2초간 그린다(1·2페이즈 범위 비교용, 리슨 서버 화면). */
	static bool IsStrikeDebugEnabled();
	/** 바닥 높이 Center에 부채꼴(AngleDegrees < 360) 또는 원을 그린다. */
	void DrawStrikeArea(const FVector& Center, const FVector& Direction, float Radius, float AngleDegrees) const;
	/** 표적 자격(옥토 컨트롤러 기준: 조작 가능·기절 아님·구역 안). */
	bool IsEligibleTarget(const AActor* Target) const;
	bool OverlapsVertically(const AActor& Other, float Tolerance) const;
	bool HasClearLine(const FVector& Start, const AActor& Other, const AActor* ExtraIgnore = nullptr) const;
	/** 맞은 플레이어에게 피해와(설정돼 있으면) Origin에서 바깥쪽 넉백을 준다. 피해를 적용했으면 true. */
	bool ApplyStrikeEffect(APDCharacterBase& Candidate, const FPDOctoStrikeEffect& Effect, const FVector& Origin);
	/** 연계 근접 대상(근접 거리·몸 정면 각도·활동 가능 플레이어 중 가장 가까움). */
	AActor* FindComboTarget() const;

	// ---- 돌진 (PDOctoAttackComponent_Charge.cpp, BigOne 돌진을 옮겨 고침) ----
	/** 표적 아래 걸을 수 있는 지면 위 캡슐 중심 높이의 지점. */
	bool FindChargeTargetPoint(const AActor& Target, FVector& OutPoint) const;
	/** 출발 지점에서 Goal까지 옥토 캡슐이 걸어서(경사·계단 포함) 지나갈 수 있다. 출발·도착은 구역 안, 도착은 NavMesh 근처. */
	bool IsChargePathClear(const FVector& StartCenter, const FVector& Goal) const;
	bool IsChargeWallHit(const FHitResult& Hit) const;
	bool IsChargeBlockedAhead(float StepDistance) const;
	/** 장애물 검사: 옥토 캡슐 응답(겹침 완화 중에도 원래 Pawn 응답), 플레이어는 장애물이 아니다. */
	void GetObstacleQuery(ECollisionChannel& OutChannel, FCollisionQueryParams& OutParams, FCollisionResponseParams& OutResponses) const;
	/** 전조가 끝났다: 제자리 회전 가속(실행 0단계, 이동·피해 없음)을 시작한다. 끝나면 BeginChargeMove. */
	void BeginChargeSpinUp();
	/** 회전 가속이 끝났다(없으면 전조 끝): 이동 설정을 바꾸고 플레이어 차단을 풀고 굴러가기 시작한다(실행 1단계). */
	void BeginChargeMove();
	/**
	 * 재생 속도가 시간에 따라 바뀌는 구간 동작(돌진 회전 가속의 구르기, 도약 비행)의 속도를 다시 맞추고
	 * 다음 구간 예약을 그 속도에 맞춘다(모든 기기, 반복 타이머). 해당 단계가 아니면 타이머를 멈춘다.
	 */
	void UpdateClipRate();
	/** 반복 타이머를 시작한다(UpdateClipRate). */
	void StartClipRateUpdates();
	/** 회전 가속 시작 후 Seconds초의 구르기 동작 재생 배율과, 그때까지 진행한 동작 시간. */
	void GetChargeSpinUpPlayback(float Seconds, float& OutRate, float& OutSequenceSeconds) const;
	void UpdateCharge(float DeltaSeconds);
	/** 지난 갱신 이후 지나간 구간(From→To)에 닿은 플레이어에게 돌진당 1회 피해. */
	void ApplyChargeDamage(const FVector& From, const FVector& To);
	/** 굴러가기를 끝내고 끝난 방식별 회복으로 넘어간다. 겹친 플레이어가 빠질 때까지 차단 해제를 유지한다. */
	void EndCharge(EPDOctoChargeEnd End);
	/**
	 * 정상 종료 직전 감속: 회복(정지 동작)으로 넘어가며 남은 거리를 일정하게 감속해 미끄러져 종료점에 멈춘다.
	 * 멈출 때까지 돌진 이동 설정·피해 판정을 유지한다(bCharging 유지).
	 */
	void BeginChargeBrake(float RemainingDistance);
	void UpdateChargeBrake(float DeltaSeconds, float RemainingDistance, float Lateral);
	/** 굴러가기·감속 이동을 멈추고 이동 설정을 되돌린다. */
	void StopChargeMovement();
	/** 돌진·도움닫기가 바꾼 걷기 속도·가속도를 되돌린다. */
	void RestoreMoveSettings();
	/** 돌진 직선 경로 검사 결과(표적별, ChargePathCheckIntervalSeconds마다만 다시 검사). 돌진·도약 시작 조건이 같이 쓴다. */
	bool IsChargePathClearCached(const AActor& Target) const;
	float GetTurnRateDegrees() const;

	// ---- 도약 (PDOctoAttackComponent_Leap.cpp, BigOne 도약을 옮겨 고침) ----
	/** 표적 발밑 바닥이 착지점으로 유효하면(구역·NavMesh·캡슐 공간·포물선 경로) OutGoal(바닥 높이)에 담는다. */
	bool FindLeapGoal(const AActor& Target, FVector& OutGoal) const;
	/** 착지점: 구역 안, NavMesh 근처, 옥토 캡슐이 장애물과 겹치지 않고 들어간다. 착지점을 옮기지는 않는다. */
	bool IsLeapGoalValid(const FVector& Goal) const;
	/** 지금 위치에서 Goal까지 포물선을 옥토 캡슐로 구간마다 검사한다(플레이어는 장애물이 아니다). */
	bool HasClearLeapPath(const FVector& StartCenter, const FVector& Goal) const;
	/** 포물선 위 위치(캡슐 중심). Alpha 0 출발, 1 착지점 바닥 위. */
	FVector GetLeapArcPoint(const FVector& StartCenter, const FVector& Goal, float Alpha) const;
	/**
	 * 도약 비행 시간 비율(0~1) → 포물선 진행 비율(0~1). 빠르게 솟아 꼭대기(LeapApexTimeRatio 시점)에서 멈칫하고 빨라지며 내려찍는다.
	 * OutRate는 진행 속도(비행 시간 기준, 일정 속도면 1)로, 비행 동작 재생 배율에 쓴다.
	 */
	float GetLeapFlightProgress(float TimeRatio, float* OutRate = nullptr) const;
	/** 고정 전 착지점 추적: 검사 간격마다 표적 발밑을 검사해 유효하면 착지점을 바꾼다. bForce면 간격과 관계없이 검사한다. */
	void UpdateLeapGoal(bool bForce);
	/** 전조가 끝났다: 고정한 착지점 쪽으로 도움닫기를 시작한다(플레이어 차단 해제). 거리가 없으면 바로 뛰어오른다. */
	void BeginLeapRunUp();
	/** 도움닫기 이동. 정한 거리를 달렸거나 벽·경계 앞이면 그 자리에서 뛰어오른다. */
	void UpdateLeapRunUp(float DeltaSeconds);
	/** 중력 없이 서버가 정한 포물선으로 날아가기 시작한다(플레이어 차단 해제). */
	void BeginLeapFlight();
	void UpdateLeapFlight(float DeltaSeconds);
	/** 비행 끝: 착지점 근처 걸을 수 있는 바닥이면 착지 피해 후 회복, 아니면 실패 낙하. */
	void CompleteLeapLanding();
	/** 피해 없이 중력으로 떨어뜨린다. 바닥에 닿으면 실패 회복을 시작한다. */
	void AbortLeapInFlight();
	void UpdateLeapFall(float DeltaSeconds);
	void BeginLeapRecovery(EPDOctoLeapEnd End);
	/** 착지점 원 안(수평·높이·가림)의 플레이어에게 착지당 1회 피해·넉백. 적용한 대상 수를 돌려준다. */
	int32 ApplyLeapDamage();
	/**
	 * 바닥 중심 Center의 원 안(대상 캡슐이 원에 닿음·발 높이 차이·Center 위에서의 가림)의 플레이어에게 피해·넉백.
	 * Hits에 이미 있는 대상은 건너뛰고, 맞힌 대상을 Hits에 더한다. LineIgnore는 가림 검사에서 무시한다(꽂힌 돌 자신).
	 */
	int32 ApplyAreaStrike(const FVector& Center, const FPDOctoLeapStrike& Strike, TSet<TObjectKey<AActor>>& Hits, const AActor* LineIgnore);

	// ---- 돌 투척 (PDOctoAttackComponent_Throw.cpp) ----
	/** 투척 진행 구간(돌마다 집기 → 조준 → 던진 뒤 → (다음 돌이 있으면) 도발). */
	enum class EThrowStage : uint8 { Grab, Aim, Follow, Taunt };
	static constexpr int32 ThrowStagesPerRock = 4;
	static uint8 MakeThrowStep(int32 RockIndex, EThrowStage Stage) { return static_cast<uint8>(1 + RockIndex * ThrowStagesPerRock + static_cast<int32>(Stage)); }
	static int32 GetThrowRockIndex(uint8 Step) { return Step > 0 ? (Step - 1) / ThrowStagesPerRock : INDEX_NONE; }
	static EThrowStage GetThrowStage(uint8 Step) { return static_cast<EThrowStage>(Step > 0 ? (Step - 1) % ThrowStagesPerRock : 0); }
	/** 손 높이(던지는 위치) 근사. 시작 조건의 궤적 검사에 쓴다. */
	FVector GetThrowReleasePoint() const;
	/** 표적 발밑 바닥(없으면 표적 발 높이). */
	bool FindThrowGoal(const AActor& Target, FVector& OutGoal) const;
	/**
	 * 예측 조준: 발밑 FootGoal에서 표적 수평 속도 × (남은 조준 시간 + 비행 시간) × ThrowLeadRatio만큼(최대 ThrowLeadMaxDistance) 앞당긴 지점.
	 * 표적에서 그 지점까지 막히면 막힌 곳 앞까지만 당기고, 그 아래 걸을 수 있는 바닥이 없으면 발 높이를 그대로 쓴다.
	 */
	FVector PredictThrowGoal(const AActor& Target, const FVector& FootGoal) const;
	bool IsThrowPathClear(const FVector& Start, const FVector& Goal, const AActor* Target) const;
	bool IsThrowPathClearCached(const AActor& Target) const;
	/** 내려찍는 순간: 옥토 둘레 고리에 돌을 솟게 한다. 놓을 수 없는 자리는 옆으로 옮기고, 끝내 없으면 건너뛴다. */
	int32 SpawnRocks();
	/** 고리 위 Yaw 방향 자리: 걸을 수 있는 바닥·구역 안·옥토에서 막히지 않음·다른 돌과 플레이어와 겹치지 않음. */
	bool FindRockSpot(float Yaw, FVector& OutGround) const;
	void AdvanceThrow();
	void BeginRockStage(int32 RockIndex, EThrowStage Stage);
	/** From번째부터 아직 바닥에 있는(집을 수 있는) 첫 돌 순번. 없으면 ThrowRocks.Num(). */
	int32 FindNextThrowRock(int32 From) const;
	void BeginThrowRecovery();
	/** 던질 돌의 표적. 첫 돌은 현재 표적, 이후는 보이는 유효 플레이어를 돌아가며 고른다. 없으면 현재 표적(유효할 때). */
	AActor* ChooseThrowTarget(int32 RockIndex);
	/** 조준 고정: 표적 발밑을 굳힌다. 표적이 없으면 마지막 고정 지점, 그것도 없으면 몸 정면 바닥. */
	void LockThrowTarget();
	void ReleaseRock(int32 RockIndex);
	void TickThrow(float DeltaTime);
	/** 비틀기 한계(ThrowAimTwistLimitDegrees) 안으로 들어올 만큼만 몸을 Direction 쪽으로 돌린다(나머지는 ABP가 상체를 비튼다). */
	void TurnWithinTwistLimit(const FVector& Direction, float DeltaTime);
	APDOctoRock* GetThrowRock(int32 RockIndex) const;
	void PresentThrow(float ElapsedSeconds);
	/** 도약 이동 상태를 끝낸다(정리 경로). 도움닫기 중이면 이동 설정을, 날던 중이면 중력을 되돌린다. */
	void StopLeapMovement();

	// ---- 돌진 중·후 플레이어 캡슐 차단 해제(BigOne 겹침 완화를 옮겨 고침) ----
	void SetPawnOverlapGrace(bool bEnable);
	void ApplyPawnCollisionResponse();
	UFUNCTION()
	void OnRep_PawnOverlapGrace();
	void BeginPawnOverlapGraceCheck();
	void CheckPawnOverlapGrace();
	void EndPawnOverlapGrace();
	bool IsOverlappingAnyPlayer() const;

	void BeginRotationControl();
	void EndRotationControl();
	void TurnToward(const FVector& Direction, float DeltaTime);

	UFUNCTION()
	void OnRep_State(const FPDOctoAttackState& PreviousState);
	/** 단계에 맞춰 동작을 재생·정지한다. 데디케이티드 서버는 하지 않는다. */
	void PresentState(const FPDOctoAttackState& PreviousState);
	const FPDOctoMeleeAnim* GetMeleeAnimForStep(int32 Step) const;
	float GetMeleeSegmentSeconds(int32 Step) const;
	/** 같은 공격·같은 단계일 때만 그 단계의 동작을 재생한다(늦은 시작 예약에서도 부른다). */
	void PlayStepAnim(uint8 AttackId, uint8 Step, float StartSeconds, float PlayRate, float BlendInSeconds);
	void StopAttackAnim(float BlendOutSeconds);
	/**
	 * 타격 FX(연출 전용). 일반 타격은 휘두른 손 본 위치, 마무리는 판정 원의 중심(균열)과 테두리(흙먼지) 바닥에 띄운다.
	 * 각 기기가 서버 판정 시각에 맞춰 예약해 띄운다(통신 없음). 같은 공격이 진행 중일 때만 띄운다.
	 */
	void SpawnStrikeFX(uint8 AttackId, uint8 Step);
	/** FX를 놓을 바닥(Point 아래, 없으면 옥토 발밑 높이). 연출 전용. */
	FVector FindFXGround(FVector Point) const;
	/**
	 * FX 하나를 띄운다(연출 전용). 나이아가라는 나이아가라로, Cascade(파티클 시스템)는 원본 그대로 띄운다.
	 * 둘 다 풀에서 가져와 끝나면 자동으로 돌려준다. 다른 종류이거나 비어 있으면 아무것도 하지 않는다.
	 */
	void SpawnFX(UFXSystemAsset* System, const FVector& Location, const FRotator& Rotation, float Scale) const;
	/** 소리들을 Location에서 재생한다(옥토 공통 3D 감쇠·사운드 클래스 적용, 데디케이티드 서버 제외). AttachTo가 있으면 따라간다. */
	void PlayOctoSounds(const TArray<FPDOctoSound>& Sounds, const FVector& Location, USceneComponent* AttachTo = nullptr) const;
	/** 구간 목록 동작 종류(돌진·도약). */
	enum class EClipSet : uint8
	{
		ChargeWindup, ChargeRoll, ChargeStop, ChargeWall,
		LeapWindup, LeapRunUp, LeapFlight, LeapLand, LeapFall, LeapFail,
		ThrowSlam, ThrowRise, ThrowGrab, ThrowAim, ThrowFollow, ThrowTaunt, ThrowRecovery,
		Transform
	};
	/** 돌진 단계별 동작: 전조(전조 시간에 맞춤) → 구르기 반복 → 끝난 방식별 회복 동작. */
	void PresentCharge(float ElapsedSeconds);
	/** 도약 단계별 동작: 전조(전조 시간에 맞춤) → 도움닫기 → 비행 → 착지(FX)·실패 낙하 → 회복 동작. */
	void PresentLeap(float ElapsedSeconds);
	/** 돌진하는 동안 발자국 FX를 하나 띄운다(반복 타이머). 돌진 단계가 아니면 타이머를 멈춘다. */
	void SpawnChargeFootstep();
	/** 돌진하는 동안 달리는 진동 카메라 흔들림(반복 타이머). 돌진 단계가 아니면 타이머를 멈춘다. */
	void PlayChargeRunShake();
	/** 내려찍기 FX를 옥토 몸에 붙여 띄운다(예약 타이머). 그 도약 비행이 아니면 띄우지 않는다. */
	void SpawnLeapSlamFX(uint8 AttackId);
	/** 도약 전조 발밑 FX(예약 타이머). 그 도약의 전조가 아니면 띄우지 않는다. */
	void SpawnLeapWindupFX(uint8 AttackId);
	/** 돌 집기 손 아래 바닥 FX(예약 타이머). 그 투척의 집기 단계가 아니면 띄우지 않는다. */
	void SpawnRockGrabFX(uint8 AttackId, uint8 Step);
	/** 투척 솟음 단계의 포효 소리(예약 타이머). 그 투척의 솟음 단계가 아니면 내지 않는다. */
	void PlayThrowRoarSound(uint8 AttackId);
	/** 돌진 전조 몸 FX를 끈다. */
	void StopChargeWindupFX();
	/** 변신 동작(변신 시간에 맞춤)과 시작 FX. */
	void PresentTransform(float ElapsedSeconds);
	/** 전조 구간 목록 전체를 전조 시간에 맞춰 늘이거나 줄여 재생한다. */
	void PlayWindupClips(EClipSet ClipSet, float WindupSeconds, float ElapsedSeconds);
	const TArray<FPDOctoAnimClip>* GetClips(EClipSet ClipSet) const;
	/** 구간 목록 전체 길이(원래 속도 기준). */
	float GetClipsLength(EClipSet ClipSet) const;
	/**
	 * 비행 시간 비율(0~1)에서 비행 동작 목록의 재생 위치와 재생 배율. 구르기는 자세 풀기 시점(LeapUnfurlProgress)까지,
	 * 자세 풀기는 거기서 착지까지에 맞춘다. 자세 풀기 구간을 정하지 않으면 목록 전체를 비행 시간에 맞춘다(2페이즈처럼 비행이 짧아져도 맞는다).
	 */
	void GetLeapFlightClipPlayback(float TimeRatio, float& OutSequenceSeconds, float& OutRate) const;
	/** 구간 목록을 목록 시간 SequenceSeconds(재생 속도 적용) 위치부터 이어 재생한다. 목록이 비면 동작을 끊는다. */
	void PlayClips(EClipSet ClipSet, float SequenceSeconds, float PlayRate);
	/**
	 * 목록의 Index번째 구간을 OffsetSeconds부터 재생하고, 구간이 끝나면 다음 구간·반복·정지를 예약한다.
	 * 예약에서 부를 때는 같은 공격·단계·순번일 때만 재생한다.
	 */
	void PlayClip(uint8 AttackId, EPDOctoAttackPhase Phase, uint8 Step, EClipSet ClipSet, int32 Index, float OffsetSeconds, float PlayRate);
	/** 마지막 구간(섹션)이 끝나면 기본 자세로 되돌린다. */
	void StopClip(uint8 AttackId, EPDOctoAttackPhase Phase, uint8 Step);
	/** 늦은 동작 시작·타격 FX 예약을 지운다(공격 종료·정리·EndPlay). */
	void ClearPresentationTimers();
	int32 PickNormalAnim(int32 Exclude) const;

	UPROPERTY(ReplicatedUsing=OnRep_State)
	FPDOctoAttackState State;
	/** 돌 조준 표적(고정 전 상체 비틀기 방향을 모든 기기가 계산한다). 조준마다 서버가 정한다. */
	UPROPERTY(Replicated)
	TObjectPtr<AActor> ThrowAimTarget;

	TWeakObjectPtr<AActor> AttackTarget;
	EPDOctoAttackResult LastResult = EPDOctoAttackResult::None;
	EPDOctoAttackType LastAttackType = EPDOctoAttackType::None;
	float LastAttackEndTime = -1.0f;
	/** 이 월드 시각 전에는 근접을 시작하지 않는다(재사용·재시도 대기). */
	float NextMeleeTime = 0.0f;
	FTimerHandle PhaseTimer;
	/** 단계 안의 한 순간(전조 중 고정, 돌 투척의 손이 돌을 잡는 순간·조준 고정). 단계가 바뀌면 비운다. */
	FTimerHandle LockTimer;
	/** 현재 타격에 이미 맞은 대상. 타격이 바뀔 때 비운다. */
	TSet<TObjectKey<AActor>> StrikeHits;
	/** 직전 공격의 2타 동작. 다음 공격의 1타가 같은 동작을 피한다. */
	int32 LastNormalAnim = INDEX_NONE;

	bool bRotationControlled = false;
	bool bSavedUseControllerRotationYaw = false;
	bool bSavedOrientRotationToMovement = false;
	bool bSavedUseControllerDesiredRotation = false;

	TWeakObjectPtr<UAnimMontage> ActiveMontage;
	/** 연타의 다음 동작을 늦게 시작하는 연출 타이머(모든 기기). 단계가 바뀌면 지운다. */
	FTimerHandle AnimStartTimer;
	/** 돌진 회전 가속 중 동작 재생 속도 갱신(연출, 모든 기기). */
	FTimerHandle ClipRateTimer;
	/** 돌진 발자국 FX 반복·도약 내려찍기 FX 예약(연출, 모든 기기). */
	FTimerHandle ChargeFootstepTimer;
	FTimerHandle LeapSlamFXTimer;
	FTimerHandle LeapWindupFXTimer;
	FTimerHandle ChargeRunShakeTimer;
	FTimerHandle RockGrabFXTimer;
	FTimerHandle ThrowRoarSoundTimer;
	/** 돌진 전조 동안 몸에 붙은 FX(전조가 끝나면 끈다). */
	TWeakObjectPtr<UFXSystemComponent> ChargeWindupFXComponent;
	int32 ChargeFootstepIndex = 0;
	/** 지금 재생 중인 구간 목록 순번(재생 속도가 바뀔 때 다음 구간 예약을 다시 맞춘다). */
	int32 ActiveClipIndex = INDEX_NONE;
	EClipSet ActiveClipSet = EClipSet::ChargeWindup;
	/** 지금 재생 중인 구간이 다음 동작으로 섞여 나가는 시간(구간 설정, 음수면 기본값). */
	float ActiveClipBlendOutSeconds = -1.0f;
	/** 타격별 FX 예약(연출, 모든 기기). 단계가 바뀌어도 지우지 않아 판정 순간과 단계 복제가 겹쳐도 빠지지 않는다. */
	FTimerHandle StrikeFXTimers[MeleeStrikeCount];

	// ---- 연계·돌진 상태 (서버) ----
	/** 돌진 정상 종료 뒤 예약된 연계 근접 대상. 다음 근접 시작이나 다른 공격 시작에서 비운다. */
	TWeakObjectPtr<AActor> PendingComboTarget;
	/** 이 월드 시각이 지나면 연계 예약은 무효다(오래된 예약으로 나중에 연계하지 않게). */
	float PendingComboExpireTime = 0.0f;
	float NextChargeTime = 0.0f;
	EPDOctoChargeEnd LastChargeEnd = EPDOctoChargeEnd::None;
	bool bCharging = false;
	FVector ChargeStartCenter = FVector::ZeroVector;
	FVector ChargeLastSweepCenter = FVector::ZeroVector;
	float ChargeElapsed = 0.0f;
	float ChargeTimeoutSeconds = 0.0f;
	bool bChargeWallBlocked = false;
	FVector ChargeWallHitCenter = FVector::ZeroVector;
	/** 정상 종료 직전 감속 중(회복 단계에서 미끄러지는 중). bCharging과 함께 켜진다. */
	bool bChargeBraking = false;
	float ChargeBrakeStartSpeed = 0.0f;
	float ChargeBrakeDuration = 0.0f;
	float ChargeBrakeElapsed = 0.0f;
	float SavedMaxWalkSpeed = 0.0f;
	float SavedMaxAcceleration = 0.0f;
	/** 돌진 시작 조건의 경로 검사 결과(표적별, 일정 간격으로만 다시 검사). */
	mutable TWeakObjectPtr<const AActor> CachedChargePathTarget;
	mutable float NextChargePathCheckTime = 0.0f;
	mutable bool bCachedChargePathClear = false;

	// ---- 도약 상태 (서버) ----
	float NextLeapTime = 0.0f;
	EPDOctoLeapEnd LastLeapEnd = EPDOctoLeapEnd::None;
	/** 현재 착지점(바닥 높이). 고정 전에는 유효한 지점일 때만 바뀌고, 고정 뒤에는 바뀌지 않는다. */
	FVector LeapGoal = FVector::ZeroVector;
	float NextLeapGoalCheckTime = 0.0f;
	/** 도약 실행 단계 순번: 도움닫기 → 비행 → (실패 시) 낙하. */
	static constexpr uint8 LeapRunUpStep = 0;
	static constexpr uint8 LeapFlightStep = 1;
	static constexpr uint8 LeapFallStep = 2;
	bool bLeapRunningUp = false;
	FVector LeapRunUpStart = FVector::ZeroVector;
	/** 이번 도움닫기 거리(착지점까지 거리의 절반 이하). */
	float LeapRunUpTargetDistance = 0.0f;
	float LeapRunUpElapsed = 0.0f;
	bool bLeapFlying = false;
	bool bLeapFalling = false;
	FVector LeapStartCenter = FVector::ZeroVector;
	float LeapElapsed = 0.0f;
	/** 도약 시작 조건의 착지점 검사 결과(표적별, 일정 간격으로만 다시 검사). */
	mutable TWeakObjectPtr<const AActor> CachedLeapGoalTarget;
	mutable float NextLeapGoalCacheTime = 0.0f;
	mutable bool bCachedLeapGoalValid = false;
	mutable FVector CachedLeapGoal = FVector::ZeroVector;

	// ---- 투척 상태 (서버) ----
	float NextThrowTime = 0.0f;
	/** 이번 투척에서 솟게 한 돌(던지는 순서). */
	TArray<TWeakObjectPtr<APDOctoRock>> ThrowRocks;
	/** 살아 있는 모든 돌(꽂혀 남은 돌 포함). 정리에 쓴다. */
	TArray<TWeakObjectPtr<APDOctoRock>> AllRocks;
	/** 직전 돌의 표적. 다음 돌은 보이는 유효 플레이어 중 그다음 사람을 노린다. */
	TWeakObjectPtr<AActor> LastThrowTarget;
	FVector ThrowGoal = FVector::ZeroVector;
	bool bHasThrowGoal = false;
	mutable TWeakObjectPtr<const AActor> CachedThrowPathTarget;
	mutable float NextThrowPathCheckTime = 0.0f;
	mutable bool bCachedThrowPathClear = false;

	/** 돌진 중·후 플레이어 캡슐을 막지 않는다(겹침은 감지). 모든 기기가 같은 응답을 쓰도록 복제한다. */
	UPROPERTY(ReplicatedUsing=OnRep_PawnOverlapGrace)
	bool bPawnOverlapGrace = false;
	TEnumAsByte<ECollisionResponse> DefaultPawnResponse = ECR_Block;
	FTimerHandle OverlapGraceTimer;

	// ---- 천장 좀비 낙하 ----
	/**
	 * 낙하 지점 Count개(같은 지점 중복 허용): 구역 안 지점을 가장 가까운 유효 플레이어까지 수평 거리순으로 세워
	 * 가까운 쪽 ZombieDropNearPointRatio(최소 Count개) 안에서 무작위로 고른다. 지점보다 많으면 다시 처음부터 돈다.
	 */
	void ChooseZombieDropPoints(int32 Count, TArray<APDOctoZombieDropPoint*>& OutPoints) const;
	/** 유효 플레이어 중 Location에서 수평으로 가장 가까운 사람. 없으면 nullptr. */
	AActor* FindNearestEligiblePlayer(const FVector& Location) const;
	/** 예고 시간이 지났다: 예약한 지점마다 좀비를 떨어뜨린다. 옥토가 죽었으면 떨어뜨리지 않는다. */
	void SpawnPendingDroppedZombies();
	/** 예고 중인 낙하(지점마다 한 마리, 같은 지점 여러 번이면 둘레로 나눔). */
	TArray<TWeakObjectPtr<APDOctoZombieDropPoint>> PendingZombieDrops;
	/** 떨어뜨린 좀비. 동시 상한과 옥토 사망 시 정리에 쓴다. */
	TArray<TWeakObjectPtr<APDZombie>> DroppedZombies;
	FTimerHandle ZombieDropTimer;
};
