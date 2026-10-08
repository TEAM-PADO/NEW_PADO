#pragma once

#include "CoreMinimal.h"
#include "PADO/AbilitySystem/Targeting/PDActionTargeting.h"
#include "PDEventOrSelfTargeting.generated.h"

/**
 * 활성화 이벤트가 대상을 주면 그 대상, 없으면 행동하는 Avatar 자신을 대상으로 삼는다.
 *
 * 회복품처럼 같은 사용 행동을 자신에게(누르기) 또는 동료에게(대상 지정) 쓰는 아이템에
 * 쓴다. 이벤트 대상은 MaxTargetDistance 안에 있어야 한다. 거리는 두 액터 위치(캡슐 중심)
 * 사이 거리다.
 */
UCLASS(meta = (DisplayName = "Event Or Self Targeting"))
class PADO_API UPDEventOrSelfTargeting : public UPDInstantActionTargeting
{
	GENERATED_BODY()

public:
	virtual bool Validate(FString& OutError) const override;
	virtual bool AcceptsActivationTarget() const override { return true; }
	virtual bool IsActivationTargetInRange(const AActor& SourceActor, const AActor& Target) const override;

	virtual void GatherTargets(
		const FPDActionTargetingContext& Context,
		FPDActionTargetingResult& OutResult) const override;

	/** 이벤트로 받은 대상까지 허용하는 거리다(cm). 기획 시험값은 2m다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Targeting", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxTargetDistance = 200.0f;
};
