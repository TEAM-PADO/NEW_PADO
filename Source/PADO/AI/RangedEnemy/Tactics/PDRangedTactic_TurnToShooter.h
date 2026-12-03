// 포함 기능
// - 주 위협과 교전하는 동안 옆·뒤의 보이지 않는 위협(옆 위협)에게 맞거나 탄이 스치면, 잠깐 반응한 뒤 그 추정 위치로 몸을 돌려 확인한다
// - 보이면 끝내고 누구를 상대할지는 컨트롤러의 주 위협 점수(어그로)에 맡긴다. 못 찾으면 끝내고 하던 상대로 돌아간다
// - 엄폐에 있거나 가까이 엄폐가 없으면(개활지) 바로 돌아본다. 그 밖에서는 사선에서 벗어나기와 함께 상위 후보로 올라
//   무작위로 갈린다(위협이 가까울수록·최근 많이 맞을수록 돌아보기 쪽이 높다). 매번 같은 반응이 나오지 않게 한다
// - 같은 위협을 다시 돌아보는 것은 돌아보기를 끝내고 몇 초 뒤부터이고, 그 대기가 끝난 뒤 새로 쏜 경우에만이다(두 위협 사이를 오가지 않게)
#pragma once

#include "CoreMinimal.h"
#include "PDRangedTactic_LookAtThreat.h"
#include "PDRangedTactic_TurnToShooter.generated.h"

UCLASS(meta=(DisplayName="Turn To Shooter"))
class PADO_API UPDRangedTactic_TurnToShooter : public UPDRangedTactic_LookAtThreat
{
	GENERATED_BODY()
public:
	/** 상황과 개활지 여부만으로 낸 점수. 같은 위협을 다시 돌아보기까지의 대기와, 대기가 끝난 뒤 새로 쐈는지도 본다. */
	float EvaluateScore(const FPDRangedSituation& S, bool bOpenGround) const;

	/** 엄폐에 있거나 개활지일 때의 점수. 사선에서 벗어나기(0.85)보다 상위 후보 폭(0.12) 넘게 높아 바로 돌아본다. */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0", ClampMax="1"))
	float PriorityScore = 1.0f;
	/** 엄폐도 개활지도 아닐 때 멀고 적게 맞았을 때의 점수. 사선에서 벗어나기와 함께 상위 후보 무작위에 걸리는 범위로 둔다. */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0", ClampMax="1"))
	float MinScore = 0.75f;
	/** 엄폐도 개활지도 아닐 때 가깝고 많이 맞았을 때의 점수. */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0", ClampMax="1"))
	float MaxScore = 0.95f;
	/** 이 거리 안이면 가까움이 최대다. */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0", Units="cm"))
	float NearDistance = 500.0f;
	/** 이 거리 밖이면 가까움이 0이다. */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0", Units="cm"))
	float FarDistance = 3000.0f;
	/** 그 위협에게 최근 최대 체력의 이 비율만큼 맞았으면 많이 맞음이 최대다. */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0.01", ClampMax="1"))
	float HeavyDamageRatio = 0.25f;
	/** 엄폐도 개활지도 아닐 때: 옆 위협이 이 시간 안에 쐈어야 돌아본다(맞은 직후의 반응). */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0", Units="s"))
	float QuickReactSeconds = 1.5f;
	/**
	 * 엄폐에 있거나 개활지일 때: 옆 위협이 이 시간 안에 쐈으면 돌아본다. 먼저 엄폐로 옮긴 뒤 도착해서 돌아보는 경우를 덮는다.
	 * 컨트롤러의 SideShooterMemorySeconds보다 길면 그 값까지만 본다.
	 */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0", Units="s"))
	float MaxSinceAttacked = 6.0f;
	/** 추정 위치가 이미 시야각 안이면(보이지 않게 가려진 곳) 점수에 곱한다. 몸을 돌려도 더 보이지 않는다. */
	UPROPERTY(EditAnywhere, Category="Turn To Shooter", meta=(ClampMin="0", ClampMax="1"))
	float InViewScale = 0.5f;

protected:
	virtual AActor* ChooseTarget(const UPDAIUtilityBrainComponent& Brain, FVector& OutLocation, float& OutScore) const override;

private:
	/** 가까이 주 위협에게서 가려지는 자리가 없다(사선에서 벗어나기가 갈 곳이 없다). 자리 찾기 결과를 잠시 재사용한다. */
	bool IsOpenGround(const UPDAIUtilityBrainComponent& Brain, const FPDRangedSituation& S) const;

	mutable double OpenGroundCheckTime = -1.0;
	mutable FVector OpenGroundCheckLocation = FVector::ZeroVector;
	mutable bool bCachedOpenGround = false;
};
