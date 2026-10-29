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
class UPDUITheme;

/**
 * 인벤토리 화면이 쓰는 위젯 클래스와 표시 값이다.
 * Project Settings → Game → "PADO Inventory UI"에서 바꾼다. 인벤토리 화면 배치는 공통 크기 설정을 따르고,
 * 패널·칸·글자·선택 강조 색은 UI 테마(PADO UI > Theme)를 따른다. 여기의 색은 아이템 종류별 타일 색만이다.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO Inventory UI"))
class PADO_API UPDInventoryUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Style")
	TSoftObjectPtr<UPDUITheme> Theme;
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** Tab·I로 여는 인벤토리 화면이다. GameMenu 레이어에 올린다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDInventoryScreenWidget> InventoryScreenClass;

	/** 제목이 달린 칸 묶음(가방 등) 하나다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDInventorySectionWidget> SectionWidgetClass;

	/** 슬롯 격자다. 칸 배경과 아이템 타일을 배치하고 드롭을 받는다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDInventorySlotGridWidget> SlotGridWidgetClass;

	/** 빈 칸 배경 하나다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDInventoryCellWidget> CellWidgetClass;

	/** 아이템 타일이다. 드래그 중 커서를 따라가는 모양으로도 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDInventoryItemWidget> ItemWidgetClass;

	/** 아이템 우클릭 메뉴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDItemActionMenuWidget> ActionMenuClass;

	/** 아이템 정보 툴팁이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDItemTooltipWidget> TooltipClass;

	/** 나누기·버리기 수량 입력창이다. Modal 레이어에 올린다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDQuantityDialogWidget> QuantityDialogClass;

	/** 칸 한 변의 크기(px)다. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout", meta = (ClampMin = "16.0"))
	float CellSize = 96.0f;

	/** 같은 칸 간격 안에서 남겨 두는 시각적 여백이다. 장비·수납·창고가 같이 쓴다. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout", meta = (ClampMin = "0.0", ClampMax = "16.0"))
	float SlotGap = 6.0f;

	/** 인벤토리 화면의 기본·가방 격자 열 수다. NPC 거래 화면은 GridColumns를 사용한다. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout", meta = (ClampMin = "4", ClampMax = "12"))
	int32 ScreenGridColumns = 5;

	/** 인벤토리 화면의 수납 구역 사이 간격이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout", meta = (ClampMin = "0.0"))
	float SectionSpacing = 8.0f;

	/** 격자 한 줄의 칸 수다. 슬롯 수와 무관하게 표시만 정한다. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout", meta = (ClampMin = "1", ClampMax = "16"))
	int32 GridColumns = 5;

	/** 창고 격자는 화면에 남는 너비만큼 칸 수를 늘린다. 최소는 GridColumns, 최대는 이 값이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Layout", meta = (ClampMin = "1", ClampMax = "32"))
	int32 StashMaxColumns = 5;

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

	/** 아이템 타일 배경 색이다. 종류마다 다르다. */
	UPROPERTY(Config, EditAnywhere, Category = "Colors")
	FLinearColor WeaponColor = FLinearColor(0.32f, 0.22f, 0.12f, 1.0f);

	UPROPERTY(Config, EditAnywhere, Category = "Colors")
	FLinearColor AmmoColor = FLinearColor(0.14f, 0.24f, 0.18f, 1.0f);

	UPROPERTY(Config, EditAnywhere, Category = "Colors")
	FLinearColor DefaultItemColor = FLinearColor(0.16f, 0.18f, 0.22f, 1.0f);

	/** 상자·시체에서 아직 정체를 확인하지 않은 아이템 타일 색이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Colors")
	FLinearColor UnrevealedItemColor = FLinearColor(0.08f, 0.08f, 0.09f, 1.0f);

	/** 정체가 드러난 좋은 아이템(Reveal Highlight)을 강조하는 색이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Colors")
	FLinearColor HighlightItemColor = FLinearColor(0.75f, 0.55f, 0.1f, 1.0f);
};
