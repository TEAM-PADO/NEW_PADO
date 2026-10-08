#pragma once

#include "CoreMinimal.h"
#include "PADO/AbilitySystem/Definition/PDAbilityDefinition.h"
#include "PDTimedActionDefinition.generated.h"

/**
 * 한 번 누르면 정해진 시간 동안 진행하고, 끝까지 가면 결과를 내는 Action Definition이다.
 * 회복품 사용이 쓴다. 입력을 떼도 끊기지 않고, 조건이 깨지면 결과 없이 중단한다.
 *
 * 진행 중에는 서버가 사용자 이동과 대상 상태를 확인한다. 끝까지 가면 OnExecute(대상)를
 * 실행하고 OnComplete(사용자)를 실행한다. 대상 조건은 필수 Fragment의 실행 조건이 정한다.
 *
 * 몽타주는 아직 받지 않는다. 사용 동작이 생기면 완료 시점은 몽타주의 Execute 노티파이,
 * 진행 시간은 그 노티파이 시각에서 계산하도록 연결한다. 그때 Duration은 몽타주가 없을 때의
 * 시간으로 남는다.
 */
UCLASS(
	BlueprintType,
	EditInlineNew,
	DefaultToInstanced,
	meta = (DisplayName = "Timed Action"))
class PADO_API UPDTimedActionDefinition : public UPDAbilityDefinition
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UPDGA_Base> GetAbilityClass() const override;

	/** 시작부터 완료까지의 시간이다. 기획 시험값은 회복품 3초다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timed Action", meta = (ClampMin = "0.05", Units = "s"))
	float Duration = 3.0f;

	/**
	 * 사용자가 이 수평 속도를 넘거나 공중에 뜨면 이동으로 보고 시작하지 않거나 중단한다(cm/s).
	 * 밀림이나 미끄러짐으로 끊기면 이 값을 조정한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timed Action", meta = (ClampMin = "0.0", Units = "cm/s"))
	float InterruptMoveSpeed = 10.0f;

	/** 진행 중 조건을 다시 확인하는 간격이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timed Action", meta = (ClampMin = "0.02", Units = "s"))
	float CheckInterval = 0.1f;

protected:
	virtual bool ValidateLifecycle(FString& OutError) const override;
};
