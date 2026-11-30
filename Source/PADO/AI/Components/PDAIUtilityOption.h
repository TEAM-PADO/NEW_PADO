// 포함 기능
// - 판단 컴포넌트(UPDAIUtilityBrainComponent)가 고르는 행동 후보 하나의 기반
// - 점수(지금 이 행동이 얼마나 그럴듯한가), 시작·갱신·끝, 고른 뒤 최소 유지 시간과 다시 고르기까지의 대기
// 후보는 컨트롤러마다 따로 만들어지는 하위 객체라서 실행 중 상태를 직접 들고 있어도 된다.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "PDAIUtilityOption.generated.h"

class UPDAIUtilityBrainComponent;

enum class EPDAIOptionStatus : uint8
{
	/** 계속한다. */
	Running,
	/** 할 일을 마쳤다. 판단이 바로 다시 고른다. */
	Finished,
};

UCLASS(Abstract, EditInlineNew, DefaultToInstanced, CollapseCategories)
class PADO_API UPDAIUtilityOption : public UObject
{
	GENERATED_BODY()
public:
	/** 0~1. 0이면 고르지 않는다. 판단 주기마다 부른다. */
	virtual float Score(const UPDAIUtilityBrainComponent& Brain) const { return 0.0f; }
	virtual void Begin(UPDAIUtilityBrainComponent& Brain) {}
	virtual EPDAIOptionStatus Tick(UPDAIUtilityBrainComponent& Brain, float DeltaSeconds) { return EPDAIOptionStatus::Running; }
	virtual void End(UPDAIUtilityBrainComponent& Brain) {}
	/** 디버그 표시용 짧은 이름. */
	virtual FString GetDebugLabel() const;
	/** 디버그 표시용 현재 세부 상태(이동 중, 기다리는 중 등). */
	virtual FString GetDebugDetail() const { return FString(); }

	/** 점수 배율. */
	UPROPERTY(EditAnywhere, Category="Utility", meta=(ClampMin="0"))
	float Weight = 1.0f;
	/** 이 행동을 하는 동안 점수에 더한다. 비슷한 점수의 행동 사이를 오가지 않게 한다. */
	UPROPERTY(EditAnywhere, Category="Utility", meta=(ClampMin="0", ClampMax="1"))
	float Inertia = 0.1f;
	/** 고른 뒤 이 시간(최소~최대 사이 무작위) 동안은 더 높은 점수가 나와도 바꾸지 않는다. 급한 사건은 예외다. */
	UPROPERTY(EditAnywhere, Category="Utility", meta=(Units="s"))
	FVector2D CommitSeconds = FVector2D(0.6, 1.2);
	/** 급한 사건(발견·피격·근접 탄)이면 유지 시간 중이라도 바꿀 수 있다. */
	UPROPERTY(EditAnywhere, Category="Utility")
	bool bInterruptibleByUrgentEvents = true;
	/** 끝난 뒤 이 시간(최소~최대 사이 무작위) 동안 다시 고르지 않는다. 같은 행동의 반복을 줄인다. */
	UPROPERTY(EditAnywhere, Category="Utility", meta=(Units="s"))
	FVector2D CooldownSeconds = FVector2D(0.0, 0.0);

	/** 판단이 기록한다. 이 시각 전에는 다시 고르지 않는다. */
	double CooldownUntil = -1.0;
	/** 디버그 표시용 마지막 점수. */
	float LastScore = 0.0f;
};
