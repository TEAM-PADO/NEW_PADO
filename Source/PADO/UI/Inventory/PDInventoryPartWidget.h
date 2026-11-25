// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/Common/PDUIChrome.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "PDInventoryPartWidget.generated.h"

/**
 * 인벤토리 화면 부품(칸·타일·패널·메뉴·툴팁)의 공통 부모다. 기본 디자인은 WBP에서 정한다.
 * 공통 역할과 프레젠테이션 설정은 명시적으로 지정한 속성에 적용한다.
 */
UCLASS(Abstract)
class PADO_API UPDInventoryPartWidget : public UUserWidget, public IPDInventoryPresentationProvider
{
	GENERATED_BODY()

public:
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const override { return InventoryPresentation; }
	/** 생성 전에 WBP 기본값이나 바깥 화면에서 정한다. 비우면 바깥 설정을 상속하며 단독 미리보기는 메인 설정을 쓴다. Appearance에 지정한 속성만 기본 WBP 디자인을 재정의한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Inventory Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> InventoryPresentation;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativePreConstruct() override;
	void ApplyPresentationAppearance();

	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	FPDUIChromeBindings SharedAppearance;
	/** Shared popups can opt in wherever their WBP is used. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	bool bLimitSharedAppearanceToInventoryPresentation = true;

};
