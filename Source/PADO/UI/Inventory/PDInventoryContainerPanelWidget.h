// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Inventory/PDInventoryLayout.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PDInventoryContainerPanelWidget.generated.h"

class UPanelWidget;
class UTextBlock;

/**
 * 인벤토리 세로 컬럼 하나다. 제목과 섹션 목록이다. 개인 인벤토리와 외부(상자·시체) 컬럼이 같이 쓴다.
 *
 *   Text_PanelTitle (TextBlock)   : "인벤토리" 등. C++가 채운다
 *   Panel_Sections  (PanelWidget) : 섹션이 쌓이는 자리. 디자이너는 비워 둔다. VerticalBox나 ScrollBox를 쓴다
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDInventoryContainerPanelWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()

public:
	void SetPanelTitle(const FText& InTitle);
	void AddSection(UWidget* Section);
	void ClearSections();
	/** 제목 아래를 고정 영역으로 사용한다. 스크롤은 전달한 내용 안에서 처리한다. */
	void SetFixedContent(UWidget* Content);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Appearance")
	FPDInventoryFrameAppearance AssembledFrame;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_PanelTitle;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPanelWidget> Panel_Sections;
};
