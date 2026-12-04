// 포함 기능
// - 보이지 않는 곳에서 맞거나, 사거리 밖에서 일방적으로 맞거나, 많이 다쳤거나, 보이는 적 앞에서 탄창이 비면
//   가까운 엄폐(위협 쪽에서 시야·총알이 막히는 자리, 가능하면 내밀어 쏠 수 있는 곳)로 옮겨 사선에서 벗어난다
// - 주 위협이 보이고 가까워도 옆·뒤의 보이지 않는 위협에게 맞거나 탄이 스치면 주 위협에게서 먼저 엄폐한다(돌아보기와 무작위로 갈린다)
// - 가는 길이 덜 드러나는 엄폐를 고른다. 몇 걸음이면 상대를 보며 쏘면서 옮기고, 멀면 쏘지 않고 뛴다
// - 엄폐가 없으면 가려지기만 하는 자리로, 그것도 없으면 몸을 낮추고 다음 판단에 맡긴다
// - 이미 엄폐에 있으면 점수가 낮다(엄폐 사격이 숨기·내밀기를 맡는다)
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_Evade.generated.h"

UCLASS(meta=(DisplayName="Evade"))
class PADO_API UPDRangedTactic_Evade : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Evade();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/**
	 * 주 위협에게서 가려지는 가까운 자리(MaxDistance 안)를 찾는다. 내밀 수 있는 엄폐가 먼저, 없으면 가려지기만 하는 자리.
	 * 찾았으면 참이고, bOutCover는 엄폐인지다. 돌아보기가 개활지인지 볼 때도 쓴다.
	 */
	bool FindRefuge(const APDRangedEnemy& Body, const FPDRangedSituation& S, PDRangedPositionQuery::FResult& OutResult, bool& bOutCover) const;

	/** 쏘는 위협이 보이지 않거나 사거리 밖일 때, 또는 옆·뒤의 보이지 않는 위협이 쐈을 때의 점수. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", ClampMax="1"))
	float UnseenShooterScore = 0.85f;
	/** 많이 다친 채 맞고 있을 때의 점수. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", ClampMax="1"))
	float WoundedScore = 0.9f;
	/** 보이는 적 앞에서 재장전해야 할 때의 점수. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", ClampMax="1"))
	float ReloadScore = 0.7f;
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", ClampMax="1"))
	float WoundedHealthRatio = 0.4f;
	/** 이미 엄폐에 있을 때 점수에 곱한다. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", ClampMax="1"))
	float InCoverScale = 0.3f;
	/** 이보다 먼 위협에게 맞으면 맞서지 않고 피한다. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", Units="cm"))
	float OutrangedDistance = 3500.0f;
	/** 이보다 가까운 적 앞에서 탄창이 비면 숨어서 재장전한다. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", Units="cm"))
	float ReloadHideDistance = 2500.0f;
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="50", Units="cm"))
	float MinDistance = 100.0f;
	/** 이보다 먼 엄폐까지는 가지 않는다(그 자리에서 다른 행동을 고른다). */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="100", Units="cm"))
	float MaxDistance = 800.0f;
	/** 경로 길이가 이 안이고 위협이 보이면 상대를 보며 쏘면서 옮긴다. 넘으면 쏘지 않고 뛴다. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", Units="cm"))
	float FireWhileMovingDistance = 400.0f;
	/** 가는 길이 위협 쪽에서 드러나는 비율에 곱해 엄폐 점수에서 뺀다. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0", ClampMax="2"))
	float ExposurePenalty = 0.5f;
	/** 도착 뒤 숨 고르는 시간(최소~최대). 그 뒤는 엄폐 사격이나 다른 행동이 이어받는다. */
	UPROPERTY(EditAnywhere, Category="Evade", meta=(Units="s"))
	FVector2D SettleSeconds = FVector2D(0.4, 1.0);
	UPROPERTY(EditAnywhere, Category="Evade", meta=(ClampMin="0.5", Units="s"))
	float TimeoutSeconds = 5.0f;

private:
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
	bool bFound = false;
	bool bArrived = false;
	bool bNeedsCrouch = false;
	float Elapsed = 0.0f;
	float SettleRemaining = 0.0f;
};
