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
class UUserWidget;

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
};

USTRUCT(BlueprintType)
struct FPDInventoryPartAppearance
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere) TSubclassOf<UUserWidget> WidgetClass;
	UPROPERTY(EditAnywhere, meta = (TitleProperty = "WidgetName")) TArray<FPDInventoryWidgetAppearance> Widgets;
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

	/** 기존 C++ 보조 배치를 쓰는 화면만 끈다. 에셋 이동으로 이 선택은 바뀌지 않는다. */
	UPROPERTY(EditAnywhere, Category = "Layout") bool bPreserveAuthoredLayout = true;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "16")) float CellSize = 80.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1")) int32 GridColumns = 4;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0")) float ItemGap = 0.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0")) float EmptyCellGap = 1.f;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0")) float SectionSpacing = 5.f;
	UPROPERTY(EditAnywhere, Category = "Layout") bool bFitStashColumnsToWidth = true;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1")) int32 StashMinColumns = 4;
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1")) int32 StashMaxColumns = 14;

	/** 기본 디자인과 별개로 선택·드롭 등의 상태 표현이 참조할 테마다. 비우면 화면 테마를 따른다. */
	UPROPERTY(EditAnywhere, Category = "Style") TSoftObjectPtr<UPDUITheme> ThemeOverride;
	UPROPERTY(EditAnywhere, Category = "Style") bool bCompactText = true;
	UPROPERTY(EditAnywhere, Category = "Style") bool bTintTooltipNameByItemType = true;
	UPROPERTY(EditAnywhere, Category = "Style") bool bShowItemOutlineStates = false;
	UPROPERTY(EditAnywhere, Category = "Style") bool bUseHSVSelectionTint = true;
	UPROPERTY(EditAnywhere, Category = "Style", meta = (ClampMin = "0", ClampMax = "1")) float SelectedTintBlend = .5f;
	UPROPERTY(EditAnywhere, Category = "Style") TArray<FPDInventoryPartAppearance> Appearance;

	float GetItemPaintSize(float Pitch) const { return FMath::Max(1.f, Pitch - ItemGap); }
	float GetCellPaintSize(float Pitch) const { return FMath::Max(1.f, Pitch - EmptyCellGap); }
	void ApplyAppearance(UUserWidget& Widget) const;
};
