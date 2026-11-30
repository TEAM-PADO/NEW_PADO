// 포함 기능
// - 보이지 않는 위협의 추정 위치를 조심스럽게 확인하러 간다(나를 쏜 위협이나 교전 중 사라진 위협이면 점수를 낮춰
//   엄폐를 끼고 다가가기가 먼저 나오게 한다. 그쪽 엄폐 길이 없으면 이 행동이 나온다)
// - 한 번 들은 발소리처럼 약한 단서면 점수를 낮춘다(멈춰 듣거나 기다리기가 이기기 쉽다)
// - 하는 동안 '위협 쪽으로 다가가는 중'(Advance 역할)으로 동료에게 보인다. 동료는 그 자리에 제압 사격을 하거나 덜 나선다
// - 다가가기: 추정 위치로 곧장 가지 않고, 그 자리가 보이면서 더 가까운 지점(가는 길이 덜 드러나는 곳)으로 한 단계씩 옮겨
//   멈춰서 살핀다. 그런 지점이 없거나 충분히 가까워지면 다음으로 넘어간다(그런 지점이 처음부터 없으면 오차 범위 안 한 곳으로 걸어간다)
// - 수색: 추정 위치 둘레에서 내 쪽에서 가려지는 자리(사람이 숨을 만한 곳)를 가까운 순으로 골라, 그 자리가 보이는 곳까지 가서
//   겨누고 확인한다. 숨을 곳이 없으면 주변을 돌아본다(수색 이동). 끝나면 기억의 신뢰도를 낮춘다(다른 단서가 없으면 곧 잊는다)
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_Investigate.generated.h"

UCLASS(meta=(DisplayName="Investigate"))
class PADO_API UPDRangedTactic_Investigate : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Investigate();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="0", ClampMax="1"))
	float BaseScore = 0.45f;
	/** 신뢰도가 이 값보다 낮은 단서는 확인하러 가지 않는다. */
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="0", ClampMax="1"))
	float MinConfidence = 0.08f;
	/** 위협이 나를 쏜 뒤(또는 본 뒤) 이 시간 안이면 점수를 낮춘다(엄폐를 끼고 다가가기가 먼저다). */
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="0", Units="s"))
	float FoughtThreatSeconds = 60.0f;
	/** 나를 쏜 위협일 때 점수에 곱한다. */
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="0", ClampMax="1"))
	float AttackedThreatScale = 0.35f;
	/** 교전 중 보았다가 사라진 위협일 때 점수에 곱한다. */
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="0", ClampMax="1"))
	float SeenThreatScale = 0.6f;
	/** 총성이 아닌 소리를 한 번만 들었고 경계가 낮을 때 점수에 곱한다. */
	UPROPERTY(EditAnywhere, Category="Investigate", meta=(ClampMin="0", ClampMax="1"))
	float SingleNoiseScale = 0.5f;

	/** 한 단계에 옮기는 거리(최대). 그 자리가 보이면서 이만큼 안의 더 가까운 지점을 찾는다. */
	UPROPERTY(EditAnywhere, Category="Approach", meta=(ClampMin="200", Units="cm"))
	float StepDistance = 900.0f;
	/** 한 단계에 위협 쪽으로 적어도 이만큼은 가까워져야 한다. */
	UPROPERTY(EditAnywhere, Category="Approach", meta=(ClampMin="0", Units="cm"))
	float MinStepGain = 250.0f;
	UPROPERTY(EditAnywhere, Category="Approach", meta=(ClampMin="0"))
	int32 MaxSteps = 3;
	/** 추정 위치에서 이 거리 안이면 다가가기를 마치고 수색한다. */
	UPROPERTY(EditAnywhere, Category="Approach", meta=(ClampMin="50", Units="cm"))
	float CloseEnoughDistance = 500.0f;
	/** 단계마다 멈춰 살피는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Approach", meta=(Units="s"))
	FVector2D PauseSeconds = FVector2D(0.8, 1.8);
	/** 볼 지점이 없어 곧장 걸어갈 때 몇 걸음 가다 멈춰 살피는 간격(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Approach", meta=(Units="s"))
	FVector2D MoveBurstSeconds = FVector2D(2.0, 4.0);
	UPROPERTY(EditAnywhere, Category="Approach", meta=(ClampMin="50", Units="cm"))
	float ArrivalRadius = 150.0f;

	/** 수색에 쓰는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Search", meta=(Units="s"))
	FVector2D SearchSeconds = FVector2D(8.0, 14.0);
	/** 확인할 숨을 곳의 최대 수. */
	UPROPERTY(EditAnywhere, Category="Search", meta=(ClampMin="1"))
	int32 HidingSpotCount = 4;
	/** 숨을 곳을 찾는 반경(오차에 따라 이 사이에서 정한다). */
	UPROPERTY(EditAnywhere, Category="Search", meta=(Units="cm"))
	FVector2D HidingSearchRadius = FVector2D(400.0, 900.0);
	/** 숨을 곳이 보이는 지점을 그 곳에서 이 거리 안에서 찾는다. */
	UPROPERTY(EditAnywhere, Category="Search", meta=(ClampMin="100", Units="cm"))
	float CheckDistance = 450.0f;
	/** 숨을 곳 하나를 겨누고 살피는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Search", meta=(Units="s"))
	FVector2D InspectSeconds = FVector2D(0.8, 1.6);

private:
	enum class EPhase : uint8 { Approach, Look, CheckMove, Inspect, Sweep };
	/** 다음 단계로 다가간다. 다가가기를 마쳤으면 수색을 시작한다. */
	void StartApproach(APDRangedEnemyController& AI, APDRangedEnemy& Body);
	/** 오차 범위 안 한 곳으로 곧장 걸어간다(볼 지점이 없을 때). */
	bool StartDirectApproach(APDRangedEnemyController& AI, const APDRangedEnemy& Body);
	void StartSearch(APDRangedEnemyController& AI, APDRangedEnemy& Body);
	/** 다음 숨을 곳을 확인하러 간다. 남은 곳이 없으면 false. */
	bool NextSpot(APDRangedEnemyController& AI, const APDRangedEnemy& Body);
	void AimAt(APDRangedEnemyController& AI, const FVector& Point, bool bScan);

	EPhase Phase = EPhase::Approach;
	bool bDirect = false;
	int32 Steps = 0;
	int32 MoveFailures = 0;
	FVector Goal = FVector::ZeroVector;
	FVector GoalEstimate = FVector::ZeroVector;
	FVector CurrentSpot = FVector::ZeroVector;
	TArray<FVector> HidingSpots;
	int32 SpotIndex = 0;
	float PhaseRemaining = 0.0f;
	float PhaseElapsed = 0.0f;
	float SearchRemaining = 0.0f;
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
	TWeakObjectPtr<AActor> Threat;
};
