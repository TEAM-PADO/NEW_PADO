// 포함 기능
// - 행동 후보(UPDAIUtilityOption)마다 점수를 매겨 하나를 고르고 실행한다
// - 정해진 순서가 없다: 비슷한 점수의 상위 후보 중 가중 무작위로 골라 같은 상황에서도 매번 같은 답이 나오지 않게 한다
// - 현재 행동에 가산점(Inertia)과 최소 유지 시간을 주어 잦은 전환을 막고, 급한 사건은 바로 다시 고른다
// 소유 컨트롤러가 상황을 갱신한 뒤 Update를 부른다(자체 Tick 없음). 서버 전용.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PDAIUtilityBrainComponent.generated.h"

class AAIController;
class UPDAIUtilityOption;

UCLASS(ClassGroup=(PD))
class PADO_API UPDAIUtilityBrainComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UPDAIUtilityBrainComponent();

	/** 상황을 갱신한 뒤 매 프레임 부른다. 판단 주기이거나 요청이 있으면 다시 고르고, 지금 행동을 갱신한다. */
	void Update(float DeltaSeconds);
	/** 다음 Update에서 다시 고른다. bUrgent면 유지 시간 중이라도 바꿀 수 있다(후보가 허용하면). */
	void RequestDecision(bool bUrgent);
	/** 지금 행동을 끝내고 아무것도 하지 않는다. */
	void Stop();

	UPDAIUtilityOption* GetActiveOption() const { return Active; }
	double GetActiveSince() const { return ActiveSince; }
	double GetTime() const;
	AAIController* GetAIController() const;
	const TArray<TObjectPtr<UPDAIUtilityOption>>& GetOptions() const { return Options; }
	template<class T> T* FindOption() const
	{
		for (UPDAIUtilityOption* Option : Options) if (T* Typed = Cast<T>(Option)) return Typed;
		return nullptr;
	}
	/** 디버그 표시용: 후보별 마지막 점수. */
	FString DescribeScores() const;

	/**
	 * 이번 판단에 쓰는 행동 후보. 파생 클래스가 GatherOptions에서 채운다(OnRegister).
	 * 후보 자체는 파생 클래스의 개별 Instanced 속성으로 둔다. 배열 하나로 저장하면 BP가 배열 전체를 저장해서
	 * 나중에 C++에 추가한 후보가 BP에 들어가지 않는다.
	 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPDAIUtilityOption>> Options;
	/** 다시 고르는 주기(최소~최대 사이 무작위). 여러 AI가 같은 프레임에 몰리지 않게 흔든다. */
	UPROPERTY(EditDefaultsOnly, Category="Utility", meta=(Units="s"))
	FVector2D DecisionIntervalSeconds = FVector2D(0.25, 0.4);
	/** 최고 점수에서 이만큼 안에 든 후보끼리 가중 무작위로 고른다. 0이면 항상 최고 점수다. */
	UPROPERTY(EditDefaultsOnly, Category="Utility", meta=(ClampMin="0", ClampMax="1"))
	float TopChoiceTolerance = 0.12f;
	/** 가중 무작위에서 점수를 이 지수로 올린다. 클수록 높은 점수 쪽으로 쏠린다. */
	UPROPERTY(EditDefaultsOnly, Category="Utility", meta=(ClampMin="1"))
	float SelectionSharpness = 3.0f;

protected:
	virtual void OnRegister() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** 행동 후보를 OutOptions에 넣는다. */
	virtual void GatherOptions(TArray<TObjectPtr<UPDAIUtilityOption>>& OutOptions) const {}

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDAIUtilityBrainTest;
#endif
	void Decide(bool bUrgent);
	void Switch(UPDAIUtilityOption* Next);
	void ScheduleNextDecision();

	UPROPERTY(Transient)
	TObjectPtr<UPDAIUtilityOption> Active;
	double ActiveSince = -1.0;
	double CommitUntil = -1.0;
	double NextDecisionTime = 0.0;
	bool bDecisionRequested = true;
	bool bUrgentRequested = false;
};
