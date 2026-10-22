#pragma once

#include "CoreMinimal.h"
#include "PADO/AbilitySystem/Fragment/PDActionFragment.h"
#include "PDRestoreHealthFragment.generated.h"

/**
 * 대상의 체력을 회복한다. 최대 체력을 넘지 않는다.
 *
 * 살아 있고 체력이 최대보다 적은 대상에게만 실행된다. 빈사는 소생 규칙으로 다룬다.
 * 필수로 두면 이 조건이 행동의 조건이 된다. 시간 행동은 시작·진행·완료 때마다 이것을 보고,
 * 최대 체력인 대상에게는 시작하지 않고 진행 중 대상이 쓰러지면 중단한다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Restore Health"))
class PADO_API UPDRestoreHealthFragment : public UPDActionFragment
{
	GENERATED_BODY()

public:
	virtual bool Validate(FString& OutError) const override;
	virtual bool CanExecute(
		const FPDActionExecutionContext& Context,
		FString& OutError) const override;
	virtual bool Execute(const FPDActionExecutionContext& Context) const override;

	/** 회복량이다. 기획 시험값은 40이다. 쓰는 사람 기준 사용자 값 규칙(Value.HealAmount)으로 보정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "0.01"))
	float Amount = 40.0f;
};
