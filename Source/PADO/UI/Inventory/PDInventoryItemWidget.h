// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UI/Common/PDUIAccentMotion.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDInventoryItemWidget.generated.h"

class UPDInputKeyWidget;
class UBorder;
class UImage;
class USizeBox;
class UTextBlock;
class UPDInventoryScreenWidget;
class UDragDropOperation;
class UTexture2D;
struct FPDInventoryItemViewData;
enum class EPDInventoryLocation : uint8;

/** 인벤토리 화면 없이 쓰는 타일(NPC 창 등)의 끌기다. 끌기 작업을 만들어 돌려준다. */
DECLARE_DELEGATE_RetVal_TwoParams(UDragDropOperation*, FPDItemTileDrag, const FPDItemInstance& /*Item*/, int32 /*SlotIndex*/);
/** 인벤토리 화면 없이 쓰는 타일의 더블클릭이다. */
DECLARE_DELEGATE_TwoParams(FPDItemTileAction, const FPDItemInstance& /*Item*/, int32 /*SlotIndex*/);

/**
 * 인벤토리 슬롯의 아이템 타일 하나다. 끌기를 시작하는 곳이고, 끄는 동안 커서를 따라가는 모양으로도 쓴다.
 * 왼쪽 버튼으로 끌고, 오른쪽 버튼으로 메뉴를 열고, 올려 두면 정보를 보여 준다.
 *
 *   SizeBox_Root      (SizeBox, 필수) : WBP의 루트다. C++가 칸 크기를 넣는다
 *   Border_Background (Border, 필수)  : 배경. 기본 틴트 역할과 브러시는 WBP가 선택한다
 *   Image_Icon        (Image, 필수)   : 아이콘. 정의에 아이콘이 없으면 숨는다
 *   아이콘의 크기·여백과 정보 띠의 겹침은 WBP가 소유한다.
 *   Text_Label        (TextBlock, 선택) : 이름
 *   Text_Count        (TextBlock, 선택) : 오른쪽 아래 숫자. 쌓인 수량 또는 무기 장전 탄이다
 *   Key_Quickslot     (PDInputKeyWidget, 필수) : 키 아이콘. 크기·위치·여백은 WBP에서 정한다
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDInventoryItemWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()

public:
	/** Keep the tile and its interaction/animation state; only changed presentation values are written. */
	void ApplyViewData(UPDInventoryScreenWidget* InScreen, const FPDInventoryItemViewData& Row, float InCellSize);
	/** Stop item-specific work before returning this tile to its owner's pool. */
	void ResetPresentation();
	/** 슬롯의 아이템을 그린다. 끄는 모양으로 쓸 때는 Screen이 없어도 된다. */
	void Setup(UPDInventoryScreenWidget* InScreen, const FPDItemInstance& InItem, int32 InSlotIndex, float InCellSize, bool bShowTooltip = true);
	/** Same square tile in a shop button; price and input belong to the outer control. */
	void SetupPreview(const FPDItemInstance& InItem, const FText& Name, UTexture2D* Icon, float InCellSize);
	void SetPreviewHovered(bool bHovered);

	/** 끄는 동안 커서를 따라가는 모양은 아래 칸의 입력을 가리지 않아야 한다. */
	void MakeHitTestInvisibleRecursive();

	/** 이 종류를 등록한 퀵슬롯 번호(0~3)를 표시한다. INDEX_NONE이면 숨긴다. 손에 든 칸이면 강조한다. */
	void SetQuickslot(int32 Quickslot, bool bHeld);

	/** 선택(클릭 후 번호 키 등록 대상) 표시를 켜고 끈다. */
	void SetSelected(bool bInSelected);

	/**
	 * 상자·시체 컬럼의 타일로 쓴다. 정체를 모르는 아이템은 "?"로 가리고 끌거나 볼 수 없다.
	 * 확인 중이면 그렇게 표시한다. 드러난 좋은 아이템은 강조 색으로 칠한다.
	 */
	void SetContainerState(bool bInUnrevealed, bool bInRevealing, bool bHighlight);
	/** Continue a UI-only discovery from its original real-time timestamp after grid rebuilding. */
	void PlayDiscovery(double StartedAt, FLinearColor ColorOverride = FLinearColor::Transparent);

	/** 창고 컬럼의 타일이다. 끌기·더블클릭 이동과 우클릭 나누기·판매·버리기를 제공한다. */
	void SetStashState();
	void SetSafePocketState() { bFromSafePocket = true; }

	const FPDItemInstance& GetItem() const { return Item; }
	int32 GetSlotIndex() const { return SlotIndex; }

	/** 화면(Screen)이 없을 때만 쓴다. 타일이 직접 끌기를 시작해 끄는 모양이 이 칸에서 출발한다. */
	FPDItemTileDrag OnExternalDrag;
	FPDItemTileAction OnExternalDoubleClick;
	/** 왼쪽 누르기다(선택). 타일을 다시 만들면 끌기가 끊기므로 받는 쪽은 선택 표시만 바꾼다. */
	FPDItemTileAction OnExternalClick;

protected:
	/** Neutral slot fill. None keeps the Designer brush; item and discovery states keep their authored colors. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	EPDUIChromeColor BackgroundFill = EPDUIChromeColor::None;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Shared Appearance")
	FPDUIChromeSelection SelectionOutline;

	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual void NativeConstruct() override;
	virtual void NativePreConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation) override;
	virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> SizeBox_Root;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Border_Background;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_Icon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Label;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Category;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Count;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPDInputKeyWidget> Key_Quickslot;

	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory|Discovery", meta = (ClampMin = "0.05", ClampMax = "2"))
	float DiscoverySeconds = .65f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory|Discovery", meta = (ClampMin = "0.001", ClampMax = "1"))
	float DiscoveryRevealFraction = .28f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory|Discovery", meta = (ClampMin = "0", ClampMax = "1"))
	float DiscoveryStartOpacity = .2f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory|Discovery", meta = (ClampMin = "0"))
	float DiscoveryStartScale = .9f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory|Discovery", meta = (ClampMin = "0", ClampMax = "3"))
	float DiscoveryStrength = 1.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory|Discovery")
	FLinearColor DiscoveryColor = FLinearColor::FromSRGBColor(FColor(168, 218, 220));

private:
	EPDInventoryLocation GetItemLocation() const;
	void UpdateBinding(UPDInventoryScreenWidget* InScreen, const FPDItemInstance& InItem, int32 InSlotIndex, float InCellSize, bool bShowTooltip);
	void RefreshItemContents(bool bFull);
	bool bBound = false;
	bool bShowStandaloneTooltip = false;
	bool bHighlighted = false;
	int32 DisplayedQuickslot = MIN_int32;
	TOptional<uint8> BoundLocation;
	bool bPreviewConfigured = false;
	FText PreviewName;
	TWeakObjectPtr<UTexture2D> PreviewIcon;
	void CaptureAuthoredAppearance();
	void RefreshBackground();
	FPDUIAccentMotion AccentMotion;
	friend class FPDInteractionDetailsTest;
	friend class FPDLootPresentationTest;
	friend class FPDInventoryIncrementalTest;
	void EnsureLootMotionTimer();
	void UpdateLootVisuals(double Now);
	void ResetLootMotion();
	TWeakPtr<FActiveTimerHandle> LootMotionTimer;
	double DiscoveryStartedAt = -1.;
	bool bSearching = false;
	FLinearColor ActiveDiscoveryColor;
	FVector2D AuthoredIconScale = FVector2D(1.f);
	float AuthoredIconOpacity = 1.f;

	FLinearColor ItemColor = FLinearColor::White;
	UPROPERTY(Transient)
	FSlateBrush AuthoredBackgroundBrush;
	FLinearColor AuthoredBackgroundColor = FLinearColor::White;
	bool bCapturedBackgroundBrush = false;
	bool bSelected = false;
	bool bPreviewHovered = false;

	/** 외부 컬럼(상자·시체·창고)의 타일이다. */
	bool bFromContainer = false;

	/** 창고 컬럼의 타일이다. */
	bool bStashTile = false;
	bool bFromSafePocket = false;

	/** 정체를 아직 모른다. */
	bool bUnrevealed = false;

	TWeakObjectPtr<UPDInventoryScreenWidget> Screen;
	FPDItemInstance Item;
	int32 SlotIndex = INDEX_NONE;
};
