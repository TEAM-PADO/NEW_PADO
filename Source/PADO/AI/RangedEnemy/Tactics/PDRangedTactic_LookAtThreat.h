// 포함 기능
// - 주 위협이 아닌 보이지 않는 위협의 추정 위치로 몸을 돌려 확인하는 행동의 공통 부분(돌아보기, 다른 위협 확인이 쓴다)
// - 잠깐 반응한 뒤 몸을 돌리고, 그쪽을 향하면 잠시 확인한다. 보이면 끝내고 누구를 상대할지는 주 위협 점수(어그로)에 맡긴다
// - 못 찾으면 끝낸다. 같은 위협은 끝낸 뒤 몇 초가 지나야 다시 확인한다
// 누구를, 얼마나 확인할지(ChooseTarget)는 파생 후보가 정한다.
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "PDRangedTactic_LookAtThreat.generated.h"

UCLASS(Abstract)
class PADO_API UPDRangedTactic_LookAtThreat : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_LookAtThreat();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/** 고른 뒤 몸을 돌리기 시작할 때까지(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Look", meta=(Units="s"))
	FVector2D ReactionSeconds = FVector2D(0.2, 0.4);
	/** 그쪽을 향한 뒤 확인하는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Look", meta=(Units="s"))
	FVector2D LookSeconds = FVector2D(1.0, 1.5);
	/** 몸 방향과 추정 위치 방향의 차이가 이 안이면 그쪽을 향한 것으로 본다. */
	UPROPERTY(EditAnywhere, Category="Look", meta=(ClampMin="1", ClampMax="90", Units="deg"))
	float FacingToleranceDegrees = 30.0f;
	/** 몸이 다 돌지 못해도(막혔을 때) 이 시간이 지나면 확인을 시작한다. */
	UPROPERTY(EditAnywhere, Category="Look", meta=(ClampMin="0.1", Units="s"))
	float TurnTimeoutSeconds = 0.8f;
	/** 같은 위협을 다시 확인하기까지(최소~최대, 확인을 끝낸 뒤부터). */
	UPROPERTY(EditAnywhere, Category="Look", meta=(Units="s"))
	FVector2D RepeatSeconds = FVector2D(4.0, 6.0);

protected:
	/** 확인할 위협과 추정 위치, 점수를 고른다. 고를 것이 없으면 nullptr이고 점수는 0이다. */
	virtual AActor* ChooseTarget(const UPDAIUtilityBrainComponent& Brain, FVector& OutLocation, float& OutScore) const;
	/** 같은 위협을 다시 확인하기까지 기다리는 중인가. */
	bool IsWaiting(const FPDRangedSituation& S, const TWeakObjectPtr<AActor>& Threat) const;
	/** 이 위협을 다시 확인해도 되는 시각(대기가 끝나는 시각). 확인한 적이 없으면 음수다. */
	double GetNextLookTime(const TWeakObjectPtr<AActor>& Threat) const;

private:
	enum class EPhase : uint8
	{
		/** 고른 직후. 하던 대로 둔다. */
		React,
		/** 추정 위치로 몸을 돌리는 중. */
		Turn,
		/** 그쪽을 보며 확인하는 중. */
		Look,
	};

	/** 추정 위치가 바뀌었으면 그쪽을 다시 본다. */
	void UpdateLookPoint(APDRangedEnemyController& AI, const FVector& Point);

	EPhase Phase = EPhase::React;
	float PhaseElapsed = 0.0f;
	float PhaseRemaining = 0.0f;
	TWeakObjectPtr<AActor> Target;
	FVector LookPoint = FVector::ZeroVector;
	/** 시작할 때의 점수. 확인하는 동안은 이 점수를 유지해 끝까지 확인한다. */
	float ActiveScore = 0.0f;
	/** 위협별로 다시 확인해도 되는 시각. */
	TMap<TWeakObjectPtr<AActor>, double> NextLookTimes;
};
