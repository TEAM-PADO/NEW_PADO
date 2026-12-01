// 포함 기능
// - 확정한 위협이 보이면 그 자리에서 교전한다: 표적을 보고 총을 들고, 사격 능력에 사격을 허용한다
// - 멀면 웅크려 쏘기도 하고, 가끔 옆으로 한두 걸음 옮기며 쏜다(가만히 선 표적이 되지 않는다)
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_Engage.generated.h"

UCLASS(meta=(DisplayName="Engage"))
class PADO_API UPDRangedTactic_Engage : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Engage();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	UPROPERTY(EditAnywhere, Category="Engage", meta=(ClampMin="0", ClampMax="1"))
	float BaseScore = 0.7f;
	/** 보이지만 맞힐 곳이 없을 때(몸이 가려짐)의 점수. 자리 바꾸기가 이기기 쉽다. */
	UPROPERTY(EditAnywhere, Category="Engage", meta=(ClampMin="0", ClampMax="1"))
	float NoFireLineScore = 0.35f;
	/** 가까울 때와 멀 때 웅크려 쏠 확률. 사이는 거리로 보간한다. */
	UPROPERTY(EditAnywhere, Category="Engage", meta=(ClampMin="0", ClampMax="1"))
	float CrouchChanceNear = 0.1f;
	UPROPERTY(EditAnywhere, Category="Engage", meta=(ClampMin="0", ClampMax="1"))
	float CrouchChanceFar = 0.5f;
	UPROPERTY(EditAnywhere, Category="Engage", meta=(ClampMin="0", Units="cm"))
	float FarDistance = 3000.0f;
	/** 옆걸음 사이 간격(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Engage", meta=(Units="s"))
	FVector2D SidestepIntervalSeconds = FVector2D(2.0, 5.0);
	UPROPERTY(EditAnywhere, Category="Engage", meta=(ClampMin="0", ClampMax="1"))
	float SidestepChance = 0.5f;
	/** 표적이 이 시간 넘게 보이지 않으면 끝낸다(잠깐 가린 것은 놓치지 않는다). */
	UPROPERTY(EditAnywhere, Category="Engage", meta=(ClampMin="0", Units="s"))
	float LostToleranceSeconds = 0.35f;

private:
	void TrySidestep(APDRangedEnemyController& AI, APDRangedEnemy& Body);
	float NextSidestepIn = 0.0f;
	float UnseenSeconds = 0.0f;
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
	TWeakObjectPtr<AActor> Target;
};
