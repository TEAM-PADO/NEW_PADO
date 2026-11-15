// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PDTimedActionProgressWidget.generated.h"

class UProgressBar;
class UTextBlock;
class UWidget;

/**
 * 시간 행동(재장전, 회복품 사용 등)의 임시 진행 막대다. 화면 아래 가운데에 진행 중일 때만 보인다.
 *
 * HUD를 이식하기 전까지 쓰는 C++ 기본 모양이다. 조종하는 몸의 ASC에 붙은 시간 행동 상태
 * (UPDAbilitySystemComponent::GetTimedActionProgress)를 매 프레임 읽는다. 입력을 가로막지 않는다.
 * 현행 RaidHUD/Inventory ViewModel은 같은 상태를 직접 표시한다. 이 클래스는 호환용으로
 * 남겨 두며 초기화 직후 숨긴다. Blueprint/외부 모듈 참조 확인 없이 삭제하지 않는다.
 *
 *   Panel_Progress (선택) : 진행 중일 때만 보이는 묶음
 *   Bar_Progress   (선택) : 진행률
 *   Text_Remaining (선택) : 남은 시간
 */
UCLASS(Blueprintable)
class PADO_API UPDTimedActionProgressWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Panel_Progress;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> Bar_Progress;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Remaining;

private:
	void BuildDefaultTree();
	void ShowProgress(bool bVisible);
};
