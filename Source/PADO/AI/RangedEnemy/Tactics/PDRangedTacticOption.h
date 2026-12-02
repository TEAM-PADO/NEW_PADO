// 포함 기능
// - 원거리 적 행동 후보의 공통 기반: 컨트롤러·몸·상황을 꺼내는 도우미와 점수 계산 도우미
#pragma once

#include "CoreMinimal.h"
#include "AITypes.h"
#include "PADO/AI/Components/PDAIUtilityOption.h"
#include "PADO/AI/RangedEnemy/PDRangedPositionQuery.h"
#include "PADO/AI/RangedEnemy/PDRangedTacticTypes.h"
#include "PDRangedTacticOption.generated.h"

class APDRangedEnemy;
class APDRangedEnemyController;
class UPDAIUtilityBrainComponent;

UCLASS(Abstract)
class PADO_API UPDRangedTacticOption : public UPDAIUtilityOption
{
	GENERATED_BODY()
public:
	virtual FString GetDebugDetail() const override { return Detail; }

protected:
	static APDRangedEnemyController* GetAI(const UPDAIUtilityBrainComponent& Brain);
	static APDRangedEnemy* GetBody(const UPDAIUtilityBrainComponent& Brain);
	/** 컨트롤러가 없으면 빈 상황을 돌려준다. */
	static const FPDRangedSituation& GetSituation(const UPDAIUtilityBrainComponent& Brain);
	/** Value가 Zero일 때 0, One일 때 1인 선형 값(0~1로 자른다). Zero > One이면 줄어드는 쪽이다. */
	static float Ramp(float Value, float Zero, float One);
	/** 무작위 범위에서 하나. */
	static float RandomIn(const FVector2D& Range);
	/** 위협의 눈 위치(보이면 실제 눈, 아니면 추정 위치 위 눈 높이). */
	static FVector GetThreatEye(const FPDRangedSituation& Situation);
	/** 자기가 낸 이동만 멈춘다. */
	static void StopOwnMove(APDRangedEnemyController& AI, FAIRequestID& MoveId);
	/** 자리 찾기 요청의 공통 부분(몸, 위협, 위협의 눈)을 채운다. */
	static PDRangedPositionQuery::FRequest MakeRequest(const APDRangedEnemy& Body, const FPDRangedSituation& Situation,
		PDRangedPositionQuery::EGoal Goal);
	/** 자리에 도착했다: 필요하면 웅크리고, 위협이 있던 쪽을 겨누며 그 근처에 나타나면 쏜다. */
	static void FaceThreatFromPosition(APDRangedEnemyController& AI, APDRangedEnemy& Body, const FPDRangedSituation& Situation, bool bCrouch);
	/**
	 * 같은 위협 쪽으로 다가가거나 측면으로 도는(Advance·Flank 역할) 다른 원거리 적 중 지금 실제로 이동 중인 수.
	 * OutAllyGoal이 있으면 처음 찾은 동료가 가는 곳을 돌려준다.
	 */
	static int32 CountAlliesClosingIn(const APDRangedEnemyController& Self, const AActor* Threat, FVector* OutAllyGoal = nullptr);

	/** 디버그 표시용 세부 상태. */
	FString Detail;
};
