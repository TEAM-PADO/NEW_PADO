// 포함 기능
// - 서버 StateTree 실행과 사망 시 정지(StateTree는 BP 컨트롤러에서 지정)
// - 시야(머리 노출 포함)·청각으로 표적·소리·마지막 목격 위치를 공용 감지 컴포넌트에 기록
// - 판단 정보(공격 가능·표적 보임·최근 단서의 소리/목격·복귀 필요) 계산과 변경 시 OnDecisionChanged
// - 이동 요청 ID별 경로 이동 실패 기록
// - 포위: 못 닿는 표적을 숨어 기다리는 동안 시야와 관계없이 표적 유지, 길이 생기면 뛰쳐나가 추적
// - 군중 회피 경로 이동(Detour Crowd), 주변에 플레이어가 없고 할 일이 없으면 판단 간격·StateTree 틱 간격을 늘림(좀비 밸런스 데이터)
// - 협동: 못 닿는 표적에게 붙잡혀 있어도(포위·던질 자리 지키기) 다른 플레이어가 때리거나 바로 곁에 오면 그쪽으로 바꿈
// - 좀비 공용 팀: 좀비끼리는 아군이라 시야가 서로를 감지하지 않음
// - 흥미를 잃은 못 닿는 표적은 표적마다 무시 시간을 둠(두 플레이어가 서로 다른 못 닿는 곳에 있어도 번갈아 쫓지 않음)
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Components/StateTreeAIComponent.h"
#include "PDZombieController.generated.h"

class APDZombie;
class UAIPerceptionComponent;
class UAISenseConfig_Hearing;
class UAISenseConfig_Sight;
class UPDAITargetSensingComponent;
class UPDZombieBalanceData;
class UPDZombieStatsData;
struct FAIStimulus;

DECLARE_MULTICAST_DELEGATE(FPDZombieDecisionChanged);

/**
 * 좀비 StateTree 컴포넌트. 할 일 없이 플레이어가 먼 좀비는 늘린 틱 간격을 유지한다.
 * 엔진 StateTree 컴포넌트는 틱이 끝날 때마다 다음 틱을 예약하며(ScheduleTickFrame), 태스크가 매 프레임 틱을 원하면 간격을 0으로 되돌린다.
 * 그래서 간격을 한 번 늘려도 다음 틱 뒤에는 매 프레임으로 돌아간다. 틱이 끝난 직후 조용한 간격을 다시 건다.
 */
UCLASS(ClassGroup=AI)
class PADO_API UPDZombieStateTreeAIComponent : public UStateTreeAIComponent
{
	GENERATED_BODY()

public:
	/** 0보다 크면 이 간격(초)으로 틱하고, 0이면 엔진 예약대로(매 프레임) 틱한다. 바로 적용한다. */
	void SetQuietTickInterval(float Interval);
	float GetQuietTickInterval() const { return QuietTickInterval; }
	virtual void TickComponent(float DeltaTime, enum ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	float QuietTickInterval = 0.0f;
};

UCLASS()
class PADO_API APDZombieController : public AAIController
{
	GENERATED_BODY()

public:
	explicit APDZombieController(const FObjectInitializer& ObjectInitializer);

	APDZombie* GetZombie() const { return Zombie.Get(); }
	AActor* GetTarget() const { return CurrentTarget.Get(); }
	/** 지금 표적에게 공격을 시작할 수 있거나 공격 중이다. 공격 중 다시 고르기에서 공격 상태가 끊기지 않게 공격 중에도 참이다. */
	bool CanAttack() const { return Decision.bCanAttack; }
	/** 활동 가능한 표적이 보인다. 빈사자는 표적으로 삼지 않는다. */
	bool IsTargetVisible() const { return Decision.bTargetVisible; }
	/** 조사할 소리가 있다. 마지막 목격 위치가 더 최근이면 거짓이고, 그 수색이 끝나면 다시 참이 된다. */
	bool HasNoise() const { return Decision.bHasNoise; }
	FVector GetNoiseLocation() const;
	/** 마지막으로 들은 소리가 총성보다 큰 소리(폭발 등)다. 조사 태스크가 더 넓게·오래 돌아본다. */
	bool IsLoudNoise() const { return bLoudNoise; }
	/** StateTree 수색 상태에 전달하는 목격 또는 피격 단서다. */
	bool HasLastSeen() const { return Decision.SearchClue != ESearchClue::None; }
	FVector GetLastSeenLocation() const;
	FVector GetSearchLocation() const;
	/** 단서를 처리한 뒤 원래 자리에서 떨어져 있거나, 원래 자리에서 이탈 거리보다 멀다. */
	bool ShouldReturnHome() const { return Decision.bShouldReturnHome; }

	/** 표적·단서를 다시 읽어 판단 정보를 갱신한다. 바뀌면 OnDecisionChanged를 보낸다. */
	void RefreshDecision();
	/**
	 * 피격 순간 공격자 위치를 수색 단서로 기억한다. 공격자도 기억해 못 닿는 표적에게 붙잡혀 있을 때 그 공격자로 바꿀 수 있게 한다.
	 * bDirectHit(실제로 맞음)이면 맞으면 쏜 사람을 아는 시간 동안 그 공격자를 시야와 관계없이 표적 후보로 본다.
	 */
	void NoticeDamageSource(const AActor& Attacker, bool bDirectHit = false);
	/** 소리 위치를 조사 단서로 기억하고 바로 판단한다(소음으로 생성된 좀비가 먼저 소음 위치를 조사할 때). */
	void InvestigateNoise(const FVector& Location, FName NoiseTag = NAME_None);
	/** 발소리를 다시 들을 수 있다(마지막으로 들은 뒤 좀비 BP의 다시 듣기 대기가 지났다). */
	bool CanHearFootstep() const;
	/** 발소리 위치를 조사하고 다시 듣기 대기를 시작한다. */
	void HearFootstep(const FVector& Location);
	/** 소리 위치 조사를 마쳤다. 단서를 지우고 바로 판단 정보를 갱신한다. */
	void FinishInvestigation();
	/** 마지막 목격 위치 수색을 마쳤다. */
	void FinishSearch();
	void FinishBlockedChase(AActor& Target);

	/**
	 * 포위: 길이 없어 닿지 못하는 표적(지붕 위 등) 아래에 서 있지 않고, 표적에게서 안 보이는 자리에 숨어 기다린다(Hiding).
	 * 숨으면 표적이 안 보이므로 포위 동안은 시야와 관계없이 표적을 유지한다. 표적까지 길이 생기면 뛰쳐나가 쫓는다(Pouncing).
	 * 자리 고르기·이동·길 확인은 추적 태스크가 한다.
	 */
	enum class ESiege : uint8 { None, Hiding, Pouncing };
	/** 숨어 기다리기를 시작한다. 이미 같은 표적을 포위 중이면 기다리는 시간은 이어 간다. */
	void BeginSiege(AActor& Target);
	/** 표적까지 길이 생겼다. 다시 보일 때까지(최대 PounceSeconds) 표적을 유지하며 쫓는다. */
	void BeginPounce();
	void EndSiege();
	bool IsHiding() const { return Siege == ESiege::Hiding; }
	ESiege GetSiege() const { return Siege; }
	/** 숨어 기다리기가 끝나는 시각. 파견 개체는 쓰지 않는다(계속 기다림). */
	float GetHideEndTime() const { return HideEndTime; }
	/** 숨은 채 맞았으면 한 번 true(자리를 다시 고르게). */
	bool ConsumeHideCompromised();
	/** 추적 태스크가 알린다: 지금 표적까지 경로가 끝까지 이어지지 않는다(부분 경로). 이 상태로 시야를 잃으면 수색 대신 포위로 들어간다. */
	void SetChasePathPartial(bool bPartial) { bChasePathPartial = bPartial; }
	/** 투척 좀비가 못 닿는 높은 표적 주변을 도는 방향(true면 반대 방향). 막히면 추적 태스크가 뒤집는다. */
	bool IsThrowOrbitReversed() const { return bThrowOrbitReversed; }
	void SetThrowOrbitReversed(bool bReversed) { bThrowOrbitReversed = bReversed; }
	/**
	 * 투척 좀비가 던질 자리를 못 찾아 던지기를 잠시 접었다. 이 시각까지 추적 태스크는 던질 자리를 찾지 않고 평소처럼 쫓는다.
	 * 추적 태스크 데이터는 상태를 다시 들어오면 초기화되므로 컨트롤러가 기억한다.
	 */
	void PauseThrowPositioning(float Until) { ThrowPositioningPausedUntil = Until; }
	bool IsThrowPositioningPaused() const;

	enum class ESearchMovement { None, Approach, Sweep };
	/** 수색 태스크가 마지막 목격 위치로 이동하는 단계와 도착 후 주변을 살피는 단계를 구분한다. 소리 조사도 도착 후 Sweep을 쓴다. */
	void SetSearchMovement(ESearchMovement Movement);
	/** 원래 자리에 도착했다. */
	void NotifyReturnedHome();

	/** 빅원이 파견한 개체(역할 Disruptor)다. 시야와 관계없이 유효 참가자를 계속 쫓고, 수색·복귀를 하지 않는다. */
	bool IsDispatched() const;
	/** 파견 시 배정한 표적. 유효한 동안 유지하고, 무효가 되면 가장 가까운 유효 참가자로 바꾼다. */
	void AssignDispatchTarget(AActor* Target) { CurrentTarget = Target; }
	/** 파견 개체가 표적에게 가기 전에 먼저 지날 동굴 출구. */
	void SetDispatchExit(const FVector& Location) { DispatchExit = Location; }
	bool GetDispatchExit(FVector& OutLocation) const;
	/** 출구를 지났거나 출구로 갈 길이 없다. */
	void ClearDispatchExit() { DispatchExit.Reset(); }

	/**
	 * 해당 이동 요청이 경로 이동 중 실패했으면 실패 시각을 돌려준다. 중단·새 요청 교체는 실패로 보지 않는다.
	 * 제자리에서 못 움직여 끝난 것(군중에 막힘, Blocked)도 길이 없는 실패가 아니라서 여기 넣지 않는다(GetMoveBlockedTime).
	 */
	bool GetMoveFailureTime(FAIRequestID RequestID, float& OutFailureTime) const;
	/** 해당 이동 요청이 막혀(군중에 끼어 제자리에서 못 움직여) 끝났으면 그 시각을 돌려준다. */
	bool GetMoveBlockedTime(FAIRequestID RequestID, float& OutBlockedTime) const;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

	UFUNCTION(BlueprintNativeEvent, Category="PADO|Zombie")
	bool IsHostile(AActor* Candidate) const;
	virtual bool IsHostile_Implementation(AActor* Candidate) const;

	/** 좀비 공용 팀 번호. 좀비 컨트롤러는 모두 이 팀이다(바꿀 수 없음). */
	static constexpr uint8 ZombieTeamId = 1;
	virtual FGenericTeamId GetGenericTeamId() const override { return FGenericTeamId(ZombieTeamId); }
	/**
	 * 엔진은 팀이 없는 몸(폰)을 중립으로 보고 컨트롤러의 팀을 찾지 않는다(FGenericTeamId::GetTeamIdentifier).
	 * 좀비 몸(죽거나 들려 컨트롤러가 없어도)은 아군, 그 밖의 폰은 컨트롤러의 팀으로 본다. 시야는 아군을 감지하지 않으므로 좀비끼리 서로 보지 않는다.
	 */
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	/** 판단 정보가 바뀌면 서버에서 발신한다. */
	FPDZombieDecisionChanged OnDecisionChanged;

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDZombieDecisionTest;
	friend class FPDZombieHearingTest;
	friend class FPDZombieBalanceTest;
#endif
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	/** 좀비 BP의 시야·청각 수치를 인지 설정에 옮긴다. */
	void ApplySenseSettings(const APDZombie& Body);
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|AI")
	TObjectPtr<UPDZombieStateTreeAIComponent> StateTreeAI;
	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Sense")
	TObjectPtr<UAIPerceptionComponent> Perception;
	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Sense")
	TObjectPtr<UAISenseConfig_Sight> SightConfig;
	UPROPERTY(VisibleAnywhere, Category="PADO|Zombie|Sense")
	TObjectPtr<UAISenseConfig_Hearing> HearingConfig;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Sense")
	TObjectPtr<UPDAITargetSensingComponent> TargetSensing;

private:
	enum class ESearchClue { None, Sight, Damage };

	struct FDecision
	{
		bool bCanAttack = false;
		bool bTargetVisible = false;
		bool bHasNoise = false;
		ESearchClue SearchClue = ESearchClue::None;
		bool bShouldReturnHome = false;
		bool operator==(const FDecision& Other) const = default;
	};

	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);
	UFUNCTION()
	void HandleZombieDied(APDZombie* DeadZombie);
	void RefreshTarget();
	/** 포위를 이어 갈 수 있는 표적: 살아 있는 적대 플레이어이고 놓치는 거리 + 숨을 자리 반경 안. */
	bool IsSiegeTargetValid(AActor* Target) const;
	/**
	 * 못 닿는 표적(Locked)에게 붙잡혀 있는 동안 대신 쫓을 다른 플레이어: 방금(스탯 '다른 플레이어에게 맞으면 바꾸는 시간') 이 좀비를 때렸거나,
	 * 바로 곁(근접 감각 거리·공격 가능 높이 차·가리지 않음)에 있다. 없으면 null.
	 */
	AActor* FindLockBreaker(const APDZombie& Body, const AActor* Locked) const;
	/** 투척 좀비가 높은 표적을 지금 자리에서 던질 수 있어 자리를 지킨다(ShouldHoldToThrow). 같은 시각·같은 표적이면 선 추적을 다시 하지 않는다. */
	bool IsHoldingToThrow(const APDZombie& Body, const AActor* Target) const;
	FDecision BuildDecision() const;
	void ApplyMovementPace(APDZombie& Body, const FDecision& CurrentDecision) const;
	void ApplyLookTarget(APDZombie& Body, const FDecision& CurrentDecision) const;
	static bool IsLoudNoiseTag(FName NoiseTag);
	/** 단서 처리 뒤 원래 자리에서 멀면 복귀를 예약한다. */
	void RequestReturnIfAway();
	void StopBehavior();
	/** 다음 판단 갱신을 예약한다. 할 일이 없고 근처에 플레이어가 없으면 간격을 늘린다. */
	void ScheduleRefresh(const FDecision& Current);
	float GetNearestPlayerDistance() const;
	/** 할 일(표적·단서·복귀)이 있거나 플레이어가 가까우면 기본 간격, 아니면 긴 간격(좀비 밸런스 데이터). */
	static float ChooseRefreshInterval(bool bBusy, float NearestPlayerDistance);
	/** 가장 가까운 플레이어가 먼 좀비 기준 거리보다 멀다. */
	static bool IsQuietDistance(float NearestPlayerDistance, const UPDZombieBalanceData& Balance);
#if WITH_EDITOR
	/** 에디터에서 이 좀비의 수치 에셋이 바뀌면 시야·청각 설정을 다시 적용한다. */
	void HandleStatsEdited(const UPDZombieStatsData& Edited);
	FDelegateHandle StatsEditedHandle;
#endif

	struct FBlockedTargetInfo
	{
		/** 흥미를 잃은 순간 표적 위치. 여기서 무시 해제 이동 거리 넘게 움직이면 다시 쫓는다. */
		FVector Location = FVector::ZeroVector;
		float Until = 0.0f;
	};

	TWeakObjectPtr<APDZombie> Zombie;
	TWeakObjectPtr<AActor> CurrentTarget;
	/** 흥미를 잃은 못 닿는 표적별 무시 정보(표적마다 따로). 이름은 테스트 호환으로 유지한다. */
	TMap<TWeakObjectPtr<AActor>, FBlockedTargetInfo> BlockedTarget;
	TOptional<FVector> DispatchExit;
	ESiege Siege = ESiege::None;
	TWeakObjectPtr<AActor> SiegeTarget;
	float HideEndTime = 0.0f;
	float PounceUntil = 0.0f;
	bool bHideCompromised = false;
	bool bChasePathPartial = false;
	bool bThrowOrbitReversed = false;
	float ThrowPositioningPausedUntil = 0.0f;
	/** 이번 판단에서 이미 본 '던질 자리 지키기' 결과(IsHoldingToThrow). */
	mutable TWeakObjectPtr<const AActor> HoldCheckTarget;
	mutable float HoldCheckTime = -1.0f;
	mutable FVector HoldCheckBodyLocation = FVector::ZeroVector;
	mutable FVector HoldCheckTargetLocation = FVector::ZeroVector;
	mutable bool bHoldCheckResult = false;
	FDecision Decision;
	/** 최근 단서를 고르기 위한 시각. 둘 다 있으면 더 늦게 생긴 쪽만 판단 정보에 낸다. */
	float NoiseTime = -1.0f;
	bool bLoudNoise = false;
	/** 이 시각 전에는 발소리를 듣지 않는다. */
	float FootstepRestUntil = 0.0f;
	float LostSightTime = -1.0f;
	TOptional<FVector> DamageClue;
	float DamageTime = -1.0f;
	/** 마지막으로 때린(또는 근처로 쏜) 플레이어와 그 시각. 표적을 골라도 지우지 않는다(수색 단서 DamageClue와 별개). 그 플레이어로 바꾸면 지운다. */
	TWeakObjectPtr<AActor> LastAttacker;
	float LastAttackTime = -1.0f;
	/** 직접 때린 플레이어와 그를 시야와 관계없이 아는 마지막 시각(근처를 지난 탄은 해당 없음). */
	TWeakObjectPtr<AActor> RevealedAttacker;
	float RevealedUntil = -1.0f;
	bool bReturnPending = false;
	bool bBehaviorStopped = false;
	ESearchMovement SearchMovement = ESearchMovement::None;
	FAIRequestID LastFailedMoveRequestID;
	float LastMoveFailureTime = -1.0f;
	FAIRequestID LastBlockedMoveRequestID;
	float LastMoveBlockedTime = -1.0f;
	FTimerHandle RefreshTimer;
};
