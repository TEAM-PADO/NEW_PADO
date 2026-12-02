// 포함 기능
// - 맞고 있거나, 같은 자리에서 피킹을 반복당하거나, 쏠 곳이 없으면 옆으로 몇 미터 자리를 옮긴다
// - 옮긴 자리에서도 위협 쪽이 보여야 한다(다른 각도). 내밀어 쏠 수 있는 엄폐가 있으면 먼저 그곳으로 간다
// - 옮기는 동안에도 보이면 쏜다. 이미 엄폐에 있으면 점수가 낮다(엄폐 사격이 숨기·내밀기를 맡는다)
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_Reposition.generated.h"

UCLASS(meta=(DisplayName="Reposition"))
class PADO_API UPDRangedTactic_Reposition : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Reposition();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/** 맞은 직후의 점수. */
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="0", ClampMax="1"))
	float HitScore = 0.78f;
	/** 같은 위협이 숨었다 나오기를 반복할 때(피킹)의 점수. */
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="0", ClampMax="1"))
	float PeekedScore = 0.72f;
	/** 탄이 스쳤을 때의 점수. */
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="0", ClampMax="1"))
	float NearMissScore = 0.6f;
	/** 보이지만 맞힐 곳이 없을 때의 점수. */
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="0", ClampMax="1"))
	float NoFireLineScore = 0.55f;
	/** 피킹으로 보는 다시 확정 횟수(최근 6초). */
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="1"))
	int32 PeekCount = 2;
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="50", Units="cm"))
	float MinDistance = 180.0f;
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="100", Units="cm"))
	float MaxDistance = 550.0f;
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="0.5", Units="s"))
	float TimeoutSeconds = 3.5f;
	/** 다른 각도의 자리로 엄폐를 먼저 찾아볼 확률. 못 찾거나 확률에서 빠지면 보이기만 하는 자리로 간다. */
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="0", ClampMax="1"))
	float CoverPreference = 0.65f;
	/** 이미 엄폐에 있을 때 점수에 곱한다. */
	UPROPERTY(EditAnywhere, Category="Reposition", meta=(ClampMin="0", ClampMax="1"))
	float InCoverScale = 0.6f;

private:
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
	float Elapsed = 0.0f;
	bool bFound = false;
};
