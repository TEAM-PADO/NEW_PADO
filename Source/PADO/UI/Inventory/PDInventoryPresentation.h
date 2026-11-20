// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "UObject/Interface.h"
#include "PDInventoryPresentation.generated.h"

class UPDInventoryPresentation;
class UPDInventorySectionWidget;
class UPDInventorySlotGridWidget;
class UPDInventoryCellWidget;
class UPDInventoryItemWidget;
class UPDItemActionMenuWidget;
class UPDItemTooltipWidget;
class UPDUITheme;
class UCommonButtonStyle;
class UUserWidget;
class UTexture2D;

/** 화면·부품이 명시한 표시 설정이다. 비어 있으면 바깥 위젯의 설정을 상속한다. */
UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UPDInventoryPresentationProvider : public UInterface
{
	GENERATED_BODY()
};

class PADO_API IPDInventoryPresentationProvider
{
	GENERATED_BODY()
public:
	virtual const TSoftObjectPtr<UPDInventoryPresentation>& GetInventoryPresentationOverride() const = 0;
};

UENUM(BlueprintType)
enum class EPDInventoryChromeColor : uint8
{
	None,
	StashPanel,
	LoadoutPanel,
	Slot,
	Line,
	Selection
};

/** 공통 WBP의 구조를 복제하지 않고 화면별로 바꿀 디자인 값이다. 지정한 속성만 재정의한다. */
USTRUCT(BlueprintType)
struct FPDInventoryWidgetAppearance
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere) FName WidgetName;
	UPROPERTY(EditAnywhere, meta = (InlineEditConditionToggle)) bool bOverrideFont = false;
	UPROPERTY(EditAnywhere, meta = (EditCondition = "bOverrideFont")) FSlateFontInfo Font;
	UPROPERTY(EditAnywhere, meta = (InlineEditConditionToggle)) bool bOverrideTextColor = false;
	UPROPERTY(EditAnywhere, meta = (EditCondition = "bOverrideTextColor")) FSlateColor TextColor;
	UPROPERTY(EditAnywhere, meta = (InlineEditConditionToggle)) bool bOverrideBrush = false;
	UPROPERTY(EditAnywhere, meta = (EditCondition = "bOverrideBrush")) FSlateBrush Brush;
	UPROPERTY(EditAnywhere, meta = (InlineEditConditionToggle)) bool bOverrideBrushColor = false;
	UPROPERTY(EditAnywhere, meta = (EditCondition = "bOverrideBrushColor")) FLinearColor BrushColor = FLinearColor::White;
	/** Color roles change only the tint of the authored brush, including search field backgrounds. */
	UPROPERTY(EditAnywhere) EPDInventoryChromeColor FillColorRole = EPDInventoryChromeColor::None;
	UPROPERTY(EditAnywhere) EPDInventoryChromeColor OutlineColorRole = EPDInventoryChromeColor::None;
	UPROPERTY(EditAnywhere) TSubclassOf<UCommonButtonStyle> ButtonStyle;
};

USTRUCT(BlueprintType)
struct FPDInventoryPartAppearance
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere) TSubclassOf<UUserWidget> WidgetClass;
	UPROPERTY(EditAnywhere, meta = (TitleProperty = "WidgetName")) TArray<FPDInventoryWidgetAppearance> Widgets;
};

/** Editable item colors; legacy/custom presentations can still use the existing project settings. */
USTRUCT(BlueprintType)
struct PADO_API FPDInventoryItemPalette
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere) FLinearColor Weapon = FLinearColor(.32f, .22f, .12f, 1.f);
	UPROPERTY(EditAnywhere) FLinearColor Ammo = FLinearColor(.14f, .24f, .18f, 1.f);
	UPROPERTY(EditAnywhere) FLinearColor Default = FLinearColor(.16f, .18f, .22f, 1.f);
	UPROPERTY(EditAnywhere) FLinearColor Unrevealed = FLinearColor(.08f, .08f, .09f, 1.f);
	UPROPERTY(EditAnywhere) FLinearColor RevealHighlight = FLinearColor(.75f, .55f, .1f, 1.f);
};

/**
 * 인벤토리 표시 규칙이다. 폴더 위치 대신 화면에서 이 에셋을 선택한다.
 * 공통 WBP가 계층과 기본 디자인을 소유하고 Appearance는 명시한 화면별 차이만 저장한다.
 * 아이템 이동·장착·구매·판매의 게임 규칙은 포함하지 않는다.
 */
UCLASS(BlueprintType)
class PADO_API UPDInventoryPresentation : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "Widgets") TSoftClassPtr<UPDInventorySectionWidget> SectionClass;
	UPROPERTY(EditAnywhere, Category = "Widgets") TSoftClassPtr<UPDInventorySlotGridWidget> GridClass;
	UPROPERTY(EditAnywhere, Category = "Widgets") TSoftClassPtr<UPDInventoryCellWidget> CellClass;
	UPROPERTY(EditAnywhere, Category = "Widgets") TSoftClassPtr<UPDInventoryItemWidget> ItemClass;
	UPROPERTY(EditAnywhere, Category = "Widgets") TSoftClassPtr<UPDItemActionMenuWidget> ActionMenuClass;
	UPROPERTY(EditAnywhere, Category = "Widgets") TSoftClassPtr<UPDItemTooltipWidget> TooltipClass;
	/** Small semantic pictograms; authored in the presentation, independently of item thumbnails. */
	UPROPERTY(EditAnywhere, Category = "Widgets") TMap<FName, TSoftObjectPtr<UTexture2D>> CategoryIcons;

	/** 기존 C++ 보조 배치를 쓰는 화면만 끈다. 에셋 이동으로 이 선택은 바뀌지 않는다. */
	UPROPERTY(EditAnywhere, Category = "Layout") bool bPreserveAuthoredLayout = true;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "16")) float CellSize = 80.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1")) int32 GridColumns = 4;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0")) float ItemGap = 0.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0")) float EmptyCellGap = 1.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0")) float SectionSpacing = 5.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0")) float AccessorySectionSpacing = 16.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0")) float StashScrollbarAllowance = 16.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1")) int32 ArmorColumns = 2;
	UPROPERTY(EditAnywhere, Category = "Layout") bool bFitStashColumnsToWidth = true;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1")) int32 StashMinColumns = 4;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1")) int32 StashMaxColumns = 14;

	/** 기본 디자인과 별개로 선택·드롭 등의 상태 표현이 참조할 테마다. 비우면 화면 테마를 따른다. */
	UPROPERTY(EditAnywhere, Category = "Style") TSoftObjectPtr<UPDUITheme> ThemeOverride;
	UPROPERTY(EditAnywhere, Category = "Style") bool bTintTooltipNameByItemType = true;
	UPROPERTY(EditAnywhere, Category = "Style") bool bShowItemOutlineStates = false;
	/** Static hover frame is optional when the item WBP provides an exterior accent. */
	UPROPERTY(EditAnywhere, Category = "Style", meta = (EditCondition = "bShowItemOutlineStates")) bool bShowItemHoverOutline = true;
	UPROPERTY(EditAnywhere, Category = "Style") bool bUseHSVSelectionTint = true;
	UPROPERTY(EditAnywhere, Category = "Style", meta = (ClampMin = "0", ClampMax = "1")) float SelectedTintBlend = .5f;
	UPROPERTY(EditAnywhere, Category = "Style", meta = (ClampMin = "0", ClampMax = "1")) float HoverTintBlend = .14f;
	/** 켜면 이 표시 설정의 팔레트를 쓴다. 끄면 기존 프로젝트 색 설정을 사용하는 호환 경로다. */
	UPROPERTY(EditAnywhere, Category = "Item Colors") bool bUsePresentationPalette = false;
	UPROPERTY(EditAnywhere, Category = "Item Colors", meta = (EditCondition = "bUsePresentationPalette")) FPDInventoryItemPalette ItemPalette;
	/** 끄면 아이템 배경의 기본 틴트는 WBP/Appearance 값을 유지한다. 선택·조사 상태는 별도로 반영한다. */
	UPROPERTY(EditAnywhere, Category = "Item Colors") bool bUseItemTypeBackground = true;
	UPROPERTY(EditAnywhere, Category = "Item Colors", meta = (ClampMin = "0", ClampMax = "1")) float RevealHighlightBlend = .6f;
	UPROPERTY(EditAnywhere, Category = "Style", meta = (ClampMin = "0")) float ItemBaseOutlineWidth = 1.f;
	UPROPERTY(EditAnywhere, Category = "Style", meta = (ClampMin = "0")) float ItemStateOutlineWidth = 2.f;
	UPROPERTY(EditAnywhere, Category = "Style", meta = (ClampMin = "0", EditCondition = "bTintTooltipNameByItemType")) float TooltipNameTintBoost = 2.5f;
	/** Lets reusable inventory WBPs apply the project chrome in this presentation. */
	UPROPERTY(EditAnywhere, Category = "Style") bool bUseSharedAppearance = false;
	/** Local chrome colors for existing custom presentations. */
	UPROPERTY(EditAnywhere, Category = "Style") TMap<EPDInventoryChromeColor, FLinearColor> ChromeColors;
	UPROPERTY(EditAnywhere, Category = "Style") TArray<FPDInventoryPartAppearance> Appearance;

	float GetItemPaintSize(float Pitch) const { return FMath::Max(1.f, Pitch - ItemGap); }
	float GetCellPaintSize(float Pitch) const { return FMath::Max(1.f, Pitch - EmptyCellGap); }
	FLinearColor GetSelectionOutlineColor(const FLinearColor& Fallback) const;
	void ApplyAppearance(UUserWidget& Widget) const;
};
