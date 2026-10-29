#pragma once

#include "CoreMinimal.h"
#include "PADO/AbilitySystem/Fragment/PDActionFragment.h"
#include "PDPlayItemMeshAnimationFragment.generated.h"

class UAnimSequenceBase;

/**
 * 행동을 준 아이템의 메시에 애니메이션을 재생하는 연출 Fragment다. 노리쇠·레버처럼 총의 부품이
 * 움직이는 동작에 쓴다. 손 동작은 캐릭터의 사용 몽타주(ActionMontage)가 맡는다.
 *
 * Fire Action의 OnExecuteStart에 두면 쏜 머신은 쏜 순간, 관찰자는 발 묶음을 받았을 때 재생해
 * 사용 몽타주와 같은 발에서 시작한다. Single·Channel Action에 두면 관찰자에게는 보이지 않는다.
 * 아이템이 스켈레탈 메시가 아니거나 애니를 비우면 아무것도 하지 않는다.
 */
UCLASS(EditInlineNew, DefaultToInstanced, meta = (DisplayName = "Play Item Mesh Animation"))
class PADO_API UPDPlayItemMeshAnimationFragment : public UPDActionFragment
{
	GENERATED_BODY()

public:
	virtual bool SupportsLocalPrediction() const override;
	virtual bool IsPresentationOnly() const override;
	virtual bool CanExecute(
		const FPDActionExecutionContext& Context,
		FString& OutError) const override;
	virtual bool Execute(const FPDActionExecutionContext& Context) const override;

	/** 아이템 메시의 스켈레톤으로 만든 애니메이션이다. 처음부터 한 번 재생한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Settings")
	TObjectPtr<UAnimSequenceBase> Animation;
};
