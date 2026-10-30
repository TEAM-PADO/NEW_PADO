// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PDInventoryPartWidget.generated.h"

/**
 * 인벤토리 화면 부품(칸·타일·패널·메뉴·툴팁)의 공통 부모다. 기본 디자인은 WBP에서 정한다.
 * 공통 테마를 선택하면 PDInventoryUI::ApplyTheme을 사용한다. 선택·강조 등 상태 표현은 별도로 갱신한다.
 */
UCLASS(Abstract)
class PADO_API UPDInventoryPartWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	bool ShouldApplyUITheme() const { return bApplyUITheme; }

protected:
	virtual void NativePreConstruct() override;

	/** 켠 부품만 인벤토리 공통 색·글꼴을 사용한다. 끄면 WBP의 기본 디자인을 보존한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bApplyUITheme = false;
};
