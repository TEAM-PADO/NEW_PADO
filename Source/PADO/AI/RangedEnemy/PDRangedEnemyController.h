#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "PDRangedEnemyController.generated.h"

class UAIPerceptionComponent;
class UStateTreeAIComponent;
struct FAIStimulus;

DECLARE_MULTICAST_DELEGATE(FPDAIDecisionChanged);

/** [기존 뼈대 참고] 감지와 StateTree를 소유하며 현재 표적의 기준 저장소가 된다. */
UCLASS()
class PADO_API APDRangedEnemyController : public AAIController
{
	GENERATED_BODY()

public:
	APDRangedEnemyController();

	FPDAIDecisionChanged OnDecisionChanged;
	AActor* GetCurrentTarget() const { return CurrentTarget; }
	bool HasVisibleTarget() const { return IsValid(CurrentTarget); }
	bool HasNoiseToInvestigate() const { return bHasNoiseToInvestigate; }
	FVector GetInvestigateLocation() const { return InvestigateLocation; }
	void ClearInvestigateNoise();

	/** [명세에 맞게 교체] 기본값은 플레이어 Pawn만 적으로 본다. 세 세력 판정은 프로젝트에서 구현한다. */
	UFUNCTION(BlueprintNativeEvent, Category="AI Test")
	bool IsHostile(AActor* Candidate) const;
	virtual bool IsHostile_Implementation(AActor* Candidate) const;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	UFUNCTION()
	void OnControlledEnemyDied(AActor* Killer);

	void SelectVisibleTarget();
	// 임시 Base를 쓰는 대상은 생존 상태를 읽는다. 일반 플레이어 Pawn은 현재 활동 가능 대상으로 본다.

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UStateTreeAIComponent> StateTreeAI;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AI Test|Components")
	TObjectPtr<UAIPerceptionComponent> Perception;

	/** [수정 이유] Task 출력과 별개로 표적을 두 번 소유하지 않는다. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Target")
	TObjectPtr<AActor> CurrentTarget;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Noise")
	FVector InvestigateLocation = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI Test|Noise")
	bool bHasNoiseToInvestigate = false;

	/** GAS의 기절·사망 태그가 바뀌어도 표적 순위를 다시 계산한다. */
	FTimerHandle TargetRefreshTimer;
};
