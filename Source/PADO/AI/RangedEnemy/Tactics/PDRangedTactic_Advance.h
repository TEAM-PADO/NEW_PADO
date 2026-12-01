// 포함 기능
// - 보이지 않는 위협(나를 쏜 적이 있거나 교전 중 시야에서 사라진 위협) 쪽으로 엄폐에서 엄폐로 한 구간씩 옮긴다
//   - 다가가기: 위협에 더 가까운 엄폐
//   - 측면: 위협에서 본 방향이 지금과 많이 다른 엄폐(그 자리를 다른 각도에서 본다)
//   - 물러나기: 많이 다쳤거나 사거리 밖에서 맞을 때 위협에서 더 먼 엄폐(곁에 동료가 있으면 덜 물러난다)
// - 같은 위협에 동료가 이미 다가가거나 돌고 있으면 다가가기 점수를 낮추고, 그래도 고르면 동료 반대쪽으로 돈다
//   (다가가기·측면 중에는 그 역할을 동료에게 보이게 둔다)
// - 가는 길이 덜 드러나는 엄폐를 고른다. 많이 드러나는 길은 쏘지 않고 뛰고, 덜 드러나면 그쪽을 겨누며 걷듯 뛴다
// - 한 구간을 가면 끝난다. 그 자리에서 내다볼지, 또 옮길지, 기다릴지는 다음 판단이 고른다
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_Advance.generated.h"

UCLASS(meta=(DisplayName="Advance"))
class PADO_API UPDRangedTactic_Advance : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Advance();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/** 다가가기·측면의 기본 점수(신뢰도에 따라 조금 더한다). */
	UPROPERTY(EditAnywhere, Category="Advance", meta=(ClampMin="0", ClampMax="1"))
	float PushScore = 0.5f;
	/** 위협이 나를 쏜 뒤 이 시간 안이거나, 본 뒤 SeenWithinSeconds 안이어야 다가간다. */
	UPROPERTY(EditAnywhere, Category="Advance", meta=(ClampMin="0", Units="s"))
	float AttackedWithinSeconds = 45.0f;
	UPROPERTY(EditAnywhere, Category="Advance", meta=(ClampMin="0", Units="s"))
	float SeenWithinSeconds = 30.0f;
	/** 다가가기 대신 측면을 고를 확률. */
	UPROPERTY(EditAnywhere, Category="Advance", meta=(ClampMin="0", ClampMax="1"))
	float FlankChance = 0.5f;
	/** 같은 위협에 동료가 이미 다가가거나 측면으로 돌고 있으면 다가가기 점수에 곱한다(한 명이 돌고 나머지는 다른 일을 하기 쉽게). */
	UPROPERTY(EditAnywhere, Category="Advance", meta=(ClampMin="0", ClampMax="1"))
	float AllyClosingInScale = 0.5f;
	/** 많이 다쳤을 때 물러나기의 최대 점수. */
	UPROPERTY(EditAnywhere, Category="Retreat", meta=(ClampMin="0", ClampMax="1"))
	float RetreatScore = 0.7f;
	/** 체력이 이 비율보다 낮으면 물러나기를 생각한다. */
	UPROPERTY(EditAnywhere, Category="Retreat", meta=(ClampMin="0", ClampMax="1"))
	float RetreatHealthRatio = 0.45f;
	/** 이보다 먼 곳에서 보이지 않게 맞으면 물러나기를 생각한다. */
	UPROPERTY(EditAnywhere, Category="Retreat", meta=(ClampMin="0", Units="cm"))
	float OutrangedDistance = 3500.0f;
	/** 사거리 밖에서 맞을 때 물러나기의 점수. */
	UPROPERTY(EditAnywhere, Category="Retreat", meta=(ClampMin="0", ClampMax="1"))
	float OutrangedRetreatScore = 0.5f;
	/** 곁(20m)에 동료가 있으면 물러나기 점수에 곱한다. */
	UPROPERTY(EditAnywhere, Category="Retreat", meta=(ClampMin="0", ClampMax="1"))
	float WithAlliesRetreatScale = 0.75f;
	/** 한 구간의 거리(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="100", Units="cm"))
	float MinBoundDistance = 300.0f;
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="200", Units="cm"))
	float MaxBoundDistance = 1200.0f;
	/** 다가가기는 위협까지 거리를 이만큼 이상 줄여야 한다. 물러나기는 이만큼 이상 늘려야 한다. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", Units="cm"))
	float MinDistanceGain = 250.0f;
	/** 측면은 위협에서 본 방향이 이만큼 이상 바뀌어야 한다. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float FlankDegrees = 20.0f;
	/** 가는 길이 위협 쪽에서 드러나는 비율에 곱해 점수에서 뺀다. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", ClampMax="2"))
	float ExposurePenalty = 0.7f;
	/** 가는 길이 이 비율보다 많이 드러나면 쏘지 않고 뛴다. */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="0", ClampMax="1"))
	float SprintExposure = 0.35f;
	/** 도착 뒤 숨 고르는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Movement", meta=(Units="s"))
	FVector2D SettleSeconds = FVector2D(0.3, 0.8);
	UPROPERTY(EditAnywhere, Category="Movement", meta=(ClampMin="1", Units="s"))
	float TimeoutSeconds = 7.0f;

private:
	enum class EMode : uint8 { Push, Flank, Retreat };
	float ComputePushScore(const FPDRangedSituation& S) const;
	float ComputeRetreatScore(const FPDRangedSituation& S) const;
	/** FlankSide가 0이 아니면 측면은 그쪽 자리만 찾는다(동료 반대쪽). */
	bool FindBound(const APDRangedEnemy& Body, const FPDRangedSituation& S, EMode InMode, float FlankSide,
		PDRangedPositionQuery::FResult& OutResult) const;
	bool bHasRole = false;

	EMode Mode = EMode::Push;
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
	bool bFound = false;
	bool bArrived = false;
	bool bNeedsCrouch = false;
	float Elapsed = 0.0f;
	float SettleRemaining = 0.0f;
};
