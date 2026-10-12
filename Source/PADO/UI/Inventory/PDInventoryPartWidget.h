// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PDInventoryPartWidget.generated.h"

/**
 * 인벤토리 화면 부품(칸·타일·패널·메뉴·툴팁)의 공통 부모다. 만들 때마다 UI 테마의 색·글꼴을 칠한다.
 * 칠하는 규칙은 PDInventoryUI::ApplyTheme에 있다. 선택·강조처럼 실행 중 바뀌는 색은 각 부품이 다시 칠한다.
 */
UCLASS(Abstract)
class PADO_API UPDInventoryPartWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativePreConstruct() override;
};
