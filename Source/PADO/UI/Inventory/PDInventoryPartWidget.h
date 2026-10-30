// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "PDInventoryPartWidget.generated.h"

/**
 * 인벤토리 화면 부품(칸·타일·패널·메뉴·툴팁)의 공통 부모다. 기본 디자인은 WBP에서 정한다.
 * 공통 테마를 선택하면 PDInventoryUI::ApplyTheme을 사용한다. 선택·강조 등 상태 표현은 별도로 갱신한다.
 */
UCLASS(Abstract)
class PADO_API UPDInventoryPartWidget : public UUserWidget, public IPDInventoryPresentationProvider
{
	GENERATED_BODY()

public:
	bool ShouldApplyUITheme() const { return bApplyUITheme; }
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const override { return InventoryPresentation; }
	/** 생성 전에 WBP 기본값이나 바깥 화면에서 정한다. 비우면 바깥 설정을 상속하며 단독 미리보기는 메인 설정을 쓴다. Appearance에 지정한 속성만 기본 WBP 디자인을 재정의한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Inventory Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> InventoryPresentation;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativePreConstruct() override;

	/** 켠 부품만 인벤토리 공통 색·글꼴을 사용한다. 끄면 WBP의 기본 디자인을 보존한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bApplyUITheme = false;
};
