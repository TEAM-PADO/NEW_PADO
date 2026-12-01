// 포함 기능
// - AI가 위협(적대 액터)에 대해 아는 것: 추정 위치, 오차, 정보 출처, 마지막으로 본 시각과 위치
// - 시야: 보이자마자 확정하지 않고 거리·시야 가장자리·자세·움직임·가린 정도에 따라 인지가 차오른다
// - 소리·피격·근접 탄·동료 정보: 정확한 좌표가 아니라 오차가 있는 위치로 기억하고, 시간이 지나면 오차가 커진다
// 판단(무엇을 할지)은 소유 컨트롤러가 정한다. 이 컴포넌트는 지각과 기억만 맡는다.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Curves/CurveFloat.h"
#include "PDAIThreatMemoryComponent.generated.h"

class AAIController;
class APawn;

/** 위협에 대해 지금 아는 정도. */
UENUM(BlueprintType)
enum class EPDAIThreatState : uint8
{
	/** 무언가 보이지만 아직 확정하지 못했다(인지가 차는 중). 위치는 대략 맞다. */
	Suspected,
	/** 지금 보이고 확정했다. 위치가 정확하다. */
	Spotted,
	/** 확정했거나 소리·피격·동료로 알게 됐지만 지금은 보이지 않는다. 위치는 추정이고 오차가 커진다. */
	Unseen,
};

/** 마지막으로 위치를 갱신한 정보의 출처. */
UENUM(BlueprintType)
enum class EPDAIThreatInfoSource : uint8
{
	Sight,
	Hearing,
	Damage,
	NearMiss,
	Ally,
};

/** 기억이 바뀐 사건. 판단이 즉시 다시 고를지 정하는 데 쓴다. */
enum class EPDAIThreatEvent : uint8
{
	Suspected,
	Spotted,
	Lost,
	Heard,
	Damaged,
	NearMiss,
	AllyReport,
	Forgotten,
};

struct FPDAIThreatRecord
{
	TWeakObjectPtr<AActor> Actor;
	EPDAIThreatState State = EPDAIThreatState::Unseen;
	/** 시야 인지 정도(0~1). 1에 닿으면 확정(Spotted)한다. */
	float Awareness = 0.0f;
	/** 이번 시야 갱신에서 시야각·거리 안이고 몸 일부가 가리지 않았다. */
	bool bInSight = false;
	/** 머리·가슴·골반 중 보인 비율(0~1). 확정 뒤에는 한 곳만 보여도 1로 친다. */
	float VisibleFraction = 0.0f;
	/** 표적이 기절 등으로 싸울 수 없다. 기억은 유지하되 공격 표적에서는 뺀다. */
	bool bIncapacitated = false;

	/** 추정 위치와 그 시점의 오차 반경. 보이지 않는 동안 오차는 시간에 따라 커진다(GetLocationError). */
	FVector KnownLocation = FVector::ZeroVector;
	float LocationError = 0.0f;
	double InfoTime = -1.0;
	EPDAIThreatInfoSource Source = EPDAIThreatInfoSource::Sight;

	FVector LastSeenLocation = FVector::ZeroVector;
	FVector LastSeenVelocity = FVector::ZeroVector;
	double LastSeenTime = -1.0;
	/** 지금 이어서 보고 있는 구간의 시작. 보이지 않으면 -1. */
	double SpottedSince = -1.0;
	double LastLostTime = -1.0;

	/** 이 위협이 나를 쏘거나 맞힌 마지막 시각(피격·근접 탄·내 쪽을 향한 총성). */
	double LastHostileActTime = -1.0;
	double LastDamageTime = -1.0;
	/** 최근 받은 피해량. DamageMemorySeconds 시간 상수로 줄어든다. */
	float RecentDamage = 0.0f;

	/** 놓쳤다가 짧은 시간 안에 다시 확정한 시각들(피킹 감지). */
	TArray<double, TInlineAllocator<6>> ReacquireTimes;

	/** 보이지 않는 동안 이 위협의 소리를 들은 시각들(같은 쪽에서 소리가 반복되는지). */
	TArray<double, TInlineAllocator<6>> HeardTimes;
	/** 마지막으로 들은 소리의 종류(Gunshot, Run 등). */
	FName LastNoiseTag = NAME_None;

	bool IsSpotted() const { return State == EPDAIThreatState::Spotted; }
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FPDAIThreatMemoryEvent, AActor* /*Threat*/, EPDAIThreatEvent /*Event*/);

/**
 * AIController에 붙인다. 소유자가 SenseUpdate를 주기적으로 부른다(자체 Tick 없음).
 * 서버에서만 쓴다. 적대 판정은 소유자가 SetHostilityFilter로 넘긴다.
 */
UCLASS(ClassGroup=(PD), meta=(BlueprintSpawnableComponent))
class PADO_API UPDAIThreatMemoryComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UPDAIThreatMemoryComponent();

	/** 적대 판정. 설정하지 않으면 플레이어 조종 Pawn만 적대로 본다. */
	void SetHostilityFilter(TFunction<bool(AActor*)> InFilter) { HostilityFilter = MoveTemp(InFilter); }
	bool IsHostile(AActor* Candidate) const;

	/** 시야를 갱신하고 오래된 기억을 정리한다. DeltaSeconds는 지난 호출부터의 시간이다. */
	void SenseUpdate(float DeltaSeconds);

	/** 들린 소리(들리는 거리 판정은 호출자가 이미 했다). 위치 오차는 들은 거리와 태그로 정한다. */
	void ReportHeardNoise(AActor* Instigator, const FVector& Location, FName Tag);
	/** 총성 한 발. 들리는 거리와 근접 탄을 이 컴포넌트가 판정한다(UPDAIShotNoticeSubsystem이 부른다). */
	void ReceiveShot(APawn& Shooter, const FVector& ShotStart, const FVector& Impact, float SpreadTan);
	/** 맞았다. Attacker의 대략적인 방향만 안다. */
	void ReportDamage(AActor* Attacker, float Damage);
	/** 동료가 알려 준 위치. Error는 그 위치의 오차 반경이다. */
	void ReportFromAlly(AActor* Target, const FVector& Location, float Error);
	/** 지금 위치를 직접 본 것으로 기록한다(시야 판정 없이). 보스가 피격·덫으로 표적을 고를 때 쓴다. */
	void RememberSighting(AActor& Target);
	/** 추정 위치를 확인했지만 없었다. 신뢰도를 크게 낮춰 다른 단서가 없으면 곧 잊게 한다. */
	void MarkSearched(const AActor* Target);
	void Forget(const AActor* Target);
	void ForgetAll();

	const TArray<FPDAIThreatRecord>& GetRecords() const { return Records; }
	const FPDAIThreatRecord* Find(const AActor* Target) const;
	/** 지금 확정해서 보고 있는 위협들. Filter가 거짓인 액터는 뺀다. */
	void GetSpottedActors(TArray<AActor*>& OutActors) const;

	/** 지금 추정 위치. 보이는 동안은 실제 위치다. */
	FVector GetEstimatedLocation(const FPDAIThreatRecord& Record) const;
	/** 지금 오차 반경. 보이는 동안은 0이다. */
	float GetLocationError(const FPDAIThreatRecord& Record) const;
	/** 0~1. 오차와 정보의 나이로 정한다. */
	float GetConfidence(const FPDAIThreatRecord& Record) const;
	/** 마지막으로 직접 본 위치(본 적 없으면 추정 위치). */
	FVector GetLastSeenLocation(const AActor* Target) const;
	/** 0(평온)~1(교전). 최근 위협 정보로 정한다. 시야 인지 속도와 판단이 함께 쓴다. */
	float GetAlertLevel() const;
	/** Window 안에서 놓쳤다가 다시 확정한 횟수(피킹 감지). */
	int32 CountRecentReacquires(const FPDAIThreatRecord& Record, float WindowSeconds) const;
	/** 최근 WindowSeconds 안에 이 위협의 소리를 들은 횟수. */
	int32 CountRecentHeard(const FPDAIThreatRecord& Record, float WindowSeconds) const;

	/** 가장 가까운 활동 가능한 표적. 기절자는 bAllowIncapacitated일 때만 대신 고른다. */
	static AActor* SelectNearest(const AActor& Observer, const TArray<AActor*>& Candidates,
		TFunctionRef<bool(AActor*)> IsEligible, bool bAllowIncapacitated);
	/** 표적이 싸울 수 없는 상태인가(기절). 죽은 표적은 기억에서 지운다. */
	static bool IsIncapacitated(const AActor& Target);

	FPDAIThreatMemoryEvent OnThreatEvent;

	// ---- 시야 설정 ----

	/** 참이면 시야 거리·각도를 컨트롤러 AIPerception의 Sight 설정에서 읽는다(보스처럼 BP에서 시야를 정하는 AI). */
	UPROPERTY(EditDefaultsOnly, Category="Sight")
	bool bUsePerceptionSightConfig = false;
	/** 처음 발견할 수 있는 최대 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Sight", meta=(ClampMin="100", Units="cm", EditCondition="!bUsePerceptionSightConfig"))
	float MaxSightDistance = 6000.0f;
	/** 이미 확정한 위협을 계속 보는 최대 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Sight", meta=(ClampMin="100", Units="cm", EditCondition="!bUsePerceptionSightConfig"))
	float LoseSightDistance = 6500.0f;
	/** 시야 반각. */
	UPROPERTY(EditDefaultsOnly, Category="Sight", meta=(ClampMin="1", ClampMax="180", Units="deg", EditCondition="!bUsePerceptionSightConfig"))
	float PeripheralHalfAngle = 75.0f;
	/** 이 거리 안은 시야각과 관계없이 느낀다(바로 옆·뒤). 인지 속도는 시야 가장자리와 같다. */
	UPROPERTY(EditDefaultsOnly, Category="Sight", meta=(ClampMin="0", Units="cm"))
	float CloseAwarenessRadius = 200.0f;
	/** 참이면 보이는 즉시 확정한다(보스). */
	UPROPERTY(EditDefaultsOnly, Category="Sight")
	bool bInstantDetection = false;

	/** 시야 정중앙에서 완전히 보이는 가만히 선 표적을 확정하기까지의 시간(초). 가로축은 거리(cm). */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection")
	FRuntimeFloatCurve DetectionSecondsByDistance;
	/** 시야 가장자리에서의 인지 시간 배율. 중앙(1)에서 가장자리까지 선형으로 늘어난다. */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="1"))
	float EdgeOfViewMultiplier = 2.5f;
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0.1"))
	float CrouchedTargetMultiplier = 1.4f;
	/** 이 속도 이하로 거의 움직이지 않는 표적. */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0.1"))
	float StillTargetMultiplier = 1.25f;
	/** 이 속도 이상으로 뛰는 표적. */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0.1"))
	float FastTargetMultiplier = 0.65f;
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0", Units="cm/s"))
	float StillSpeed = 50.0f;
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0", Units="cm/s"))
	float FastSpeed = 380.0f;
	/** 몸의 1/3만 보일 때의 배율. 다 보이면 1이다. */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="1"))
	float PartialVisibilityMultiplier = 2.0f;
	/** 경계 수준이 최대일 때의 배율(위협이 있는 걸 알고 살피는 중). */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0.05", ClampMax="1"))
	float FullAlertMultiplier = 0.5f;
	/** 놓친 위협을 추정 위치 근처에서 다시 볼 때의 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0.01", ClampMax="1"))
	float ReacquireMultiplier = 0.2f;
	/** 인지가 이 값에 닿으면 '무언가 보인다'(Suspected)로 기록한다. */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0.05", ClampMax="0.95"))
	float SuspicionThreshold = 0.3f;
	/** 시야에서 사라진 동안 인지가 줄어드는 속도(초당). */
	UPROPERTY(EditDefaultsOnly, Category="Sight|Detection", meta=(ClampMin="0"))
	float AwarenessDecayPerSecond = 0.3f;

	// ---- 기억 ----

	/** 보이지 않는 동안 오차가 커지는 속도. 플레이어가 그만큼 움직였을 수 있다고 본다. */
	UPROPERTY(EditDefaultsOnly, Category="Memory", meta=(ClampMin="0", Units="cm/s"))
	float UnseenErrorGrowthSpeed = 220.0f;
	UPROPERTY(EditDefaultsOnly, Category="Memory", meta=(ClampMin="100", Units="cm"))
	float MaxLocationError = 2500.0f;
	/** 시야에서 놓친 순간 마지막 속도로 이만큼 앞을 추정 위치로 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Memory", meta=(ClampMin="0", Units="s"))
	float LostPredictionSeconds = 0.4f;
	/** 새 정보 없이 이 시간이 지나면 잊는다. */
	UPROPERTY(EditDefaultsOnly, Category="Memory", meta=(ClampMin="1", Units="s"))
	float ForgetSeconds = 60.0f;
	/**
	 * 위치 오차가 신뢰도를 깎는 최대 비율. 오차가 최대여도 신뢰도는 (1 - 이 값)배까지만 떨어진다.
	 * "어디 있는지는 흐려졌지만 그 근처에 누가 있었다"는 믿음은 오차보다 오래간다. 잊는 시점은 ForgetSeconds가 정한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Memory", meta=(ClampMin="0", ClampMax="1"))
	float ErrorConfidenceWeight = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category="Memory", meta=(ClampMin="0.1", Units="s"))
	float DamageMemorySeconds = 4.0f;

	// ---- 소리·피격 ----

	/** 소리 위치 오차 = 거리 × 비율(최소 MinNoiseError). 태그별로 지정하고 없으면 DefaultNoiseErrorRatio다. */
	UPROPERTY(EditDefaultsOnly, Category="Hearing")
	TMap<FName, float> NoiseErrorRatioByTag;
	UPROPERTY(EditDefaultsOnly, Category="Hearing", meta=(ClampMin="0"))
	float DefaultNoiseErrorRatio = 0.25f;
	UPROPERTY(EditDefaultsOnly, Category="Hearing", meta=(ClampMin="0", Units="cm"))
	float MinNoiseError = 150.0f;
	/** 이 태그의 소음 메시지를 총성으로 본다(ReceiveShot). */
	UPROPERTY(EditDefaultsOnly, Category="Hearing")
	FName GunshotTag = TEXT("Gunshot");
	/** 총성이 들리는 거리. 총기 소음 데이터의 MaxRange(좀비 청각 기준)와 따로 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Hearing", meta=(ClampMin="0", Units="cm"))
	float GunshotHearingDistance = 8000.0f;
	/** 탄이 이 거리 안을 지나가면 나를 쏜 것으로 본다. */
	UPROPERTY(EditDefaultsOnly, Category="Hearing", meta=(ClampMin="0", Units="cm"))
	float NearMissRadius = 300.0f;
	/** 피격 방향 오차 = 거리 × 비율(최소 MinDamageError). */
	UPROPERTY(EditDefaultsOnly, Category="Hearing", meta=(ClampMin="0"))
	float DamageErrorRatio = 0.12f;
	UPROPERTY(EditDefaultsOnly, Category="Hearing", meta=(ClampMin="0", Units="cm"))
	float MinDamageError = 200.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDAIThreatMemoryTest;
#endif
	APawn* GetObserver() const;
	double Now() const;
	FPDAIThreatRecord* FindMutable(const AActor* Target);
	FPDAIThreatRecord& FindOrAdd(AActor& Target);
	void GetSightLimits(float& OutMaxDistance, float& OutLoseDistance, float& OutHalfAngle) const;
	/** 머리·가슴·골반 중 보이는 비율. bStopAtFirst면 하나만 보여도 1을 돌려준다. */
	float TraceVisibleFraction(const APawn& Observer, const FVector& Eye, AActor& Target, bool bStopAtFirst) const;
	float GetDetectionSeconds(const FPDAIThreatRecord& Record, AActor& Target, float Distance, float AngleRatio) const;
	/** 새 추정 정보를 합친다. 더 정확한 최근 정보가 있으면 위치는 바꾸지 않는다. 합쳤으면 참. */
	bool MergeEstimate(FPDAIThreatRecord& Record, const FVector& Location, float Error, EPDAIThreatInfoSource Source);
	FVector SampleWithin(const FVector& Center, float Error) const;
	void Broadcast(AActor* Threat, EPDAIThreatEvent Event);
	void FlushEvents();

	TArray<FPDAIThreatRecord> Records;
	TArray<TPair<TWeakObjectPtr<AActor>, EPDAIThreatEvent>> PendingEvents;
	bool bDeferEvents = false;
	TFunction<bool(AActor*)> HostilityFilter;
};
