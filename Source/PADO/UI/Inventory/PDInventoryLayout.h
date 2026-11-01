#pragma once

#include "CoreMinimal.h"

class UBorder;
class UTextBlock;
class UWidget;
class UWidgetTree;
class UPDUITheme;

/** C++가 생성하는 인벤토리 패널 프레임이다. 프레임은 테마를 사용하고, 기존 WBP 제목의 디자인은 선택해서 적용한다. */
namespace PDInventoryLayout
{
	UBorder* MakePanel(UWidgetTree& Tree, UTextBlock& Title, UWidget& Content, const UPDUITheme& Theme, bool bApplyTitleTheme);
	/** A null title styles only the newly generated frame, preserving the authored heading. */
	void ApplyPanelTheme(UBorder& Panel, UTextBlock* Title, const UPDUITheme& Theme);
}
