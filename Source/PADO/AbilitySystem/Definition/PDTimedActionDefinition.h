#pragma once

#include "CoreMinimal.h"
#include "PADO/AbilitySystem/Definition/PDAbilityDefinition.h"
#include "PDTimedActionDefinition.generated.h"

class UAnimMontage;
class USoundBase;

/**
 * 한 번 누르면 정해진 시간 동안 진행하고, 끝까지 가면 결과를 내는 Action Definition이다.
 * 회복품 사용이 쓴다. 입력을 떼도 끊기지 않고, 조건이 깨지면 결과 없이 중단한다.
 *
 * 진행 중에는 사용자를 느리게 하고, 서버가 사용자가 땅에 있는지와 대상 상태를 확인한다. 끝까지 가면 OnExecute(대상)를
 * 실행하고 OnComplete(사용자)를 실행한다. 대상 조건은 필수 Fragment의 실행 조건이 정한다.
 *
 * ActionMontage를 넣으면 사용 동작으로 튼다(회복 주사, 2026-12-07). 시간은 여전히 Duration(연구 보정 포함)이
 * 정하고, 몽타주는 그 시간 동안 한 번 재생되도록 재생률을 맞춘다. ActionMontage.PlayRate는 쓰지 않는다.
 * 상체 슬롯 몽타주를 쓰면 이동하면서도 다리는 걷는 동작을 유지한다.
 * 다른 사람(팀원)에게 쓰면 OtherTargetMontage를 대신 튼다(상체로 손 뻗기, 2026-12-07).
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
	UPDTimedActionDefinition();

	virtual TSubclassOf<UPDGA_Base> GetAbilityClass() const override;

	/**
	 * 행동을 시작할 때 사용자 몸에서 낸다(모든 화면). 중간에 끊기면 멈춘다. 비우면 소리가 없다.
	 * 기본값은 회복 주사(SW_Heal_StabPush)다. 대형 주사(DA_Item_Medkit)는 SW_Heal_BigSyringe로 바꾼다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timed Action|Sound")
	TObjectPtr<USoundBase> StartSound;

	/** 시작부터 완료까지의 시간이다. 기획 시험값은 회복품 3초다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timed Action", meta = (ClampMin = "0.05", Units = "s"))
	float Duration = 3.0f;

	/**
	 * 진행 중 사용자 이동 속도에 곱하는 배율이다. 1이면 느려지지 않는다. 움직여도 끊기지 않지만 땅에서 떨어지면
	 * (점프·낙하·등반) 시작하지 않거나 중단한다. 기본값은 회복품 시험값이다(사용자 결정 2026-12-02).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timed Action", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MoveSpeedScale = 0.5f;

	/** 진행 중 조건을 다시 확인하는 간격이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timed Action", meta = (ClampMin = "0.02", Units = "s"))
	float CheckInterval = 0.1f;

	/**
	 * 다른 사람(팀원)에게 쓸 때의 사용 동작이다. ActionMontage처럼 사용 시간에 맞춰 늘이거나 줄여 튼다.
	 * 비우면 자기에게 쓸 때와 같은 ActionMontage를 쓴다. 전신 슬롯(이름에 FullBody) 몽타주를 넣으면 그동안
	 * 사용자는 제자리에 멈춘다. 기본값은 상체로 손 뻗기(AM_TeammateHeal_Reach_Upper)다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timed Action|Animation")
	TObjectPtr<UAnimMontage> OtherTargetMontage;

protected:
	virtual bool ValidateLifecycle(FString& OutError) const override;
};
