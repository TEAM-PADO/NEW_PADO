// 포함 기능
// - 무언가 보였거나(확정 전), 소리·피격·동료 정보가 막 들어왔을 때: 멈춰서 그쪽을 보며 살핀다
// - 바로 달려가지 않는다. 확인하러 갈지, 자리에서 겨누고 기다릴지는 다음 판단이 정한다
// - 가까운 총성이면 엄폐에 있지 않을 때 몇 걸음 안의 엄폐로 몸을 옮긴다(없으면 몸을 낮춘다)
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTacticOption.h"
#include "AITypes.h"
#include "PDRangedTactic_Alert.generated.h"

UCLASS(meta=(DisplayName="Alert"))
class PADO_API UPDRangedTactic_Alert : public UPDRangedTacticOption
{
	GENERATED_BODY()
public:
	UPDRangedTactic_Alert();
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const override;
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) override;
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) override;
	virtual void End(UPDAIUtilityBrainComponent& Brain) override;

	/** 무언가 보일 때(확정 전)의 점수. */
	UPROPERTY(EditAnywhere, Category="Alert", meta=(ClampMin="0", ClampMax="1"))
	float SuspectedScore = 0.75f;
	/** 소리·피격·동료 정보가 막 들어왔을 때의 점수. */
	UPROPERTY(EditAnywhere, Category="Alert", meta=(ClampMin="0", ClampMax="1"))
	float FreshInfoScore = 0.62f;
	/** 이 시간 안에 들어온 정보를 '막 들어온' 것으로 본다. */
	UPROPERTY(EditAnywhere, Category="Alert", meta=(ClampMin="0", Units="s"))
	float FreshInfoSeconds = 3.0f;
	/** 살피는 시간(최소~최대). */
	UPROPERTY(EditAnywhere, Category="Alert", meta=(Units="s"))
	FVector2D LookSeconds = FVector2D(1.5, 3.5);
	/** 총성·근접 탄으로 경계할 때 웅크릴 확률. */
	UPROPERTY(EditAnywhere, Category="Alert", meta=(ClampMin="0", ClampMax="1"))
	float CrouchChanceOnShot = 0.35f;
	/** 이보다 가까운 곳의 총성을 들으면, 엄폐에 있지 않을 때 가까운 엄폐로 몸을 옮긴다. */
	UPROPERTY(EditAnywhere, Category="Alert", meta=(ClampMin="0", Units="cm"))
	float GunshotCoverDistance = 3000.0f;
	/** 총성을 듣고 옮길 엄폐의 최대 거리. 더 멀면 그 자리에서 몸을 낮춘다. */
	UPROPERTY(EditAnywhere, Category="Alert", meta=(ClampMin="100", Units="cm"))
	float GunshotCoverMaxDistance = 600.0f;

private:
	float Remaining = 0.0f;
	FVector LookPoint = FVector::ZeroVector;
	FAIRequestID MoveId = FAIRequestID::InvalidRequest;
	bool bMovingToCover = false;
	bool bNeedsCrouch = false;
};
