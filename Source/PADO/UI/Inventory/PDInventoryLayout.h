#pragma once

#include "CoreMinimal.h"

class UBorder;
class UTextBlock;
class UWidget;
class UWidgetTree;
class UPDUITheme;

/** 인벤토리 패널의 공통 프레임. 색·글꼴·여백은 화면 테마를 따른다. */
namespace PDInventoryLayout
{
	UBorder* MakePanel(UWidgetTree& Tree, UTextBlock& Title, UWidget& Content, const UPDUITheme& Theme);
	void ApplyPanelTheme(UBorder& Panel, UTextBlock& Title, const UPDUITheme& Theme);
}
