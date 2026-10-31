#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "PDInventoryUISettings.generated.h"

class UPDInventoryCellWidget;
class UPDInventoryItemWidget;
class UPDInventoryScreenWidget;
class UPDInventorySectionWidget;
class UPDInventorySlotGridWidget;
class UPDItemActionMenuWidget;
class UPDItemTooltipWidget;
class UPDQuantityDialogWidget;
class UPDStashPageTabsWidget;
class UPDUITheme;
class UPDInventoryPresentation;

/**
 * 화면별 표시 설정과 공통 입력·아이템 종류 색이다.
 * WBP 참조·크기·화면별 디자인 차이는 MainPresentation / TradePresentation 에셋에서 정한다.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO Inventory UI"))
class PADO_API UPDInventoryUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> MainPresentation;
	UPROPERTY(Config, EditAnywhere, Category = "Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> TradePresentation;
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** Tab·I로 여는 인벤토리 화면이다. GameMenu 레이어에 올린다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDInventoryScreenWidget> InventoryScreenClass;

	/** 나누기·버리기 수량 입력창이다. Modal 레이어에 올린다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDQuantityDialogWidget> QuantityDialogClass;

	/** 메인/NPC가 함께 쓰는 검색·정렬·페이지 줄이다. 모양은 이 WBP에서 편집한다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDStashPageTabsWidget> StashControlsClass;

	/** NPC 거래 창의 창고 탭 한 쪽에 표시할 칸 수다. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout", meta = (ClampMin = "1"))
	int32 StashPageSize = 50;

	/** NPC 창 왼쪽 칸에서 가방·배낭이 차지할 수 있는 최대 높이(왼쪽 칸 높이 대비)다. 넘치면 가방 쪽이 스크롤되고 창고는 나머지를 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout", meta = (ClampMin = "0.1", ClampMax = "0.9"))
	float TradeInventoryMaxHeightRatio = 0.5f;

	/** NPC 거래 창의 창고 이전·다음 탭으로 가는 키다. */
	UPROPERTY(Config, EditAnywhere, Category = "Input")
	FKey StashPreviousPageKey = EKeys::Q;

	UPROPERTY(Config, EditAnywhere, Category = "Input")
	FKey StashNextPageKey = EKeys::E;

	/** 이전 표시 설정의 호환 색이다. 현재 메인/NPC 색은 Presentation의 ItemPalette에서 편집한다. */
	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor WeaponColor = FLinearColor(0.32f, 0.22f, 0.12f, 1.0f);

	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor AmmoColor = FLinearColor(0.14f, 0.24f, 0.18f, 1.0f);

	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor DefaultItemColor = FLinearColor(0.16f, 0.18f, 0.22f, 1.0f);

	/** 상자·시체에서 아직 정체를 확인하지 않은 아이템 타일 색이다. */
	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor UnrevealedItemColor = FLinearColor(0.08f, 0.08f, 0.09f, 1.0f);

	/** 정체가 드러난 좋은 아이템(Reveal Highlight)을 강조하는 색이다. */
	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor HighlightItemColor = FLinearColor(0.75f, 0.55f, 0.1f, 1.0f);
};
