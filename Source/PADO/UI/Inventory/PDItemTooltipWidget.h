// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PDItemTooltipWidget.generated.h"

class UTextBlock;
struct FPDItemInstance;
struct FPDItemTooltipData;
enum class EPDInventoryLocation : uint8;

/**
 * 커서를 따라다니는 아이템 정보 패널이다. 입력을 가로막지 않는다.
 *
 *   Text_Name     (TextBlock, 필수) : 이름. 팔레트의 주요 글자색을 따른다
 *   Text_Rarity   (TextBlock, 선택) : 종류(무기·탄약·잡동사니)
 *   Text_Desc     (TextBlock, 선택) : 무기는 장전 탄과 탄종, 탄약은 규격. 없으면 숨는다
 *   Text_Stats    (TextBlock, 선택) : 이전 레이아웃의 수량과 무게
 *   Text_HealValue·Text_UseTimeValue : 실제 사용 효과와 연구 보정값
 *   Text_QuantityValue·Text_WeightValue : 수량과 총 무게
 *   Text_EquipmentStats : 장비·가방의 실제 효과
 *   Text_Enchants·Text_Buy·Text_Sell (선택) : 쓰지 않아 숨긴다
 *   Text_Tags      (TextBlock, 선택) : 사격 방식·탄 규격 같은 짧은 꼬리표
 *   TooltipStatList (패널, 선택)     : 능력치 막대 줄(StatRowClass)을 채운다. 있으면 회복·사용 시간·장비 효과 글 줄은 숨는다
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDItemTooltipWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()

public:
	/** 아이템 정보를 채운다. 퀵슬롯에 등록된 종류면 그 번호(0~3)를 넘긴다. */
	void Configure(const FPDItemInstance& Item, int32 Quickslot = INDEX_NONE, bool bShowContextHint = true);
	void ConfigureForLocation(const FPDItemInstance& Item, EPDInventoryLocation Location, int32 Quickslot = INDEX_NONE,
		const FText& SourceName = FText::GetEmpty(), const FText& QuickTransferHint = FText::GetEmpty());
	void PositionAtCursor(FVector2D MousePosition, FVector2D ViewportSize);
	static FVector2D CalculatePosition(FVector2D MousePosition, FVector2D TooltipSize, FVector2D ViewportSize);
	void BeginEntrance();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float DeltaSeconds) override;

	/** 능력치 막대 한 줄 WBP다. 비우면 막대 없이 기존 글 줄을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Tooltip")
	TSubclassOf<class UPDItemStatRowWidget> StatRowClass;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Name;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Rarity;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Desc;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Stats;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Enchants;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Buy;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Sell;

private:
	void ApplyData(const FPDItemInstance& Item, const FPDItemTooltipData& Data);
	FSlateColor AuthoredNameColor;
	bool bNameTintApplied = false;
	float EntranceElapsed = MAX_flt;
	TOptional<float> AuthoredEntranceOpacity;
};
