// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidgetPool.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "PDInventorySlotGridWidget.generated.h"

class UBorder;
class UCanvasPanel;
class UCanvasPanelSlot;
class UImage;
class USizeBox;
class APlayerState;
class UPDInventoryCellWidget;
class UPDInventoryComponent;
class UPDLootContainerComponent;
struct FPDItemContainer;
struct FPDItemContainerEntry;
struct FPDItemInstance;
class UPDInventoryDragDropOperation;
class UPDInventoryItemWidget;
class UPDInventoryScreenWidget;
struct FPDInventoryGridViewData;

/**
 * 슬롯형 인벤토리 격자 하나다. 빈 칸 배경, 아이템 타일, 놓을 자리 미리보기를 그리고 놓기를 받는다.
 * 슬롯 번호는 왼쪽 위부터 줄 단위로 센다. 한 줄의 칸 수는 설정(GridColumns)을 따른다.
 *
 * 계층 순서가 곧 기능이다. 칸 배경이 아이템 아래에 있고, 그 사이의 판이 빈 칸 위 끌기를 받는다.
 *
 *   SizeBox_Grid        (SizeBox)     : 크기는 C++가 정한다(줄 칸 수 × 칸 크기)
 *   └ Overlay 등 겹치기 컨테이너
 *     ├ Canvas_Cells    (CanvasPanel) : 빈 칸. C++가 채운다
 *     └ Border_HitTest  (Border)      : 빈 칸 위 끌기를 받는 판. 투명 브러시를 쓴다(숨기면 안 된다)
 *       └ Canvas_Items  (CanvasPanel) : 아이템 타일. C++가 채운다
 *         └ Image_Preview (Image, 선택) : 놓을 자리 미리보기. 없으면 C++가 만든다
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDInventorySlotGridWidget : public UPDInventoryPartWidget
{
	GENERATED_BODY()

public:
	UPDInventorySlotGridWidget(const FObjectInitializer& ObjectInitializer);
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	void SetScreen(UPDInventoryScreenWidget* InScreen);
	/** Render prepared client data. Existing WBP hierarchy and input handlers are reused. */
	void RefreshViewData(const FPDInventoryGridViewData& Data, float InCellSize);
	/** UI-only reveal history belongs to one viewed container/session. */
	void SetLootPresentationContext(const UObject* Context);
	/** Existing reveal notifications arrive before the grid refresh; retain only the visual start time. */
	void QueueDiscovery(const FGuid& ItemId);
	void RefreshSafePocket(const UPDInventoryComponent& Inventory, float InCellSize);

	/**
	 * 인벤토리 내용으로 칸과 타일을 다시 그린다. ReservedQuantities(칸 번호 → 수량)가 있으면 그만큼 빼고 그린다
	 * (NPC 창에서 판매 칸에 올린 수량). 다 빠지면 그 칸은 비어 보인다.
	 * StorageEquipmentSlot이 INDEX_NONE이면 기본 칸을, 배낭·조끼 장착칸이면 그 장비가 더한 칸을 그린다.
	 */
	void Refresh(const UPDInventoryComponent& Inventory, float InCellSize, int32 StorageEquipmentSlot = INDEX_NONE, const TMap<int32, int32>* ReservedQuantities = nullptr);

	/** 기본 칸과 메고 있는 배낭 칸을 한 격자에 이어 그린다. NPC 창에서 통합 휴대품 표시에 사용한다. */
	void RefreshCarried(const UPDInventoryComponent& Inventory, float InCellSize, const TMap<int32, int32>* ReservedQuantities = nullptr);

	/** 화면 없이 쓰는 격자(NPC 창)의 타일 끌기·더블클릭·누르기다. 다음 Refresh부터 타일에 붙는다. */
	void SetExternalItemHandlers(const FPDItemTileDrag& InDrag, const FPDItemTileAction& InDoubleClick,
		const FPDItemTileAction& InClick = FPDItemTileAction());

	/**
	 * 개인 창고의 한 구간(FirstSlot부터 Count칸, NPC 창의 창고 탭)을 그린다. 칸 번호는 실제 창고 칸이다.
	 * ReservedQuantities(칸 번호 → 수량)만큼 빼고 그린다(판매 칸에 올린 수량).
	 */
	void RefreshStashPage(const UPDInventoryComponent& Inventory, float InCellSize, int32 FirstSlot, int32 Count,
		const TMap<int32, int32>* ReservedQuantities = nullptr);

	/** 화면 없이 쓰는 격자(NPC 판매 칸)에 칸 번호별 아이템을 그린다. 칸은 InSlotCount개다. */
	void RefreshEntries(const TArray<FPDItemContainerEntry>& Entries, int32 InSlotCount, float InCellSize);

	/** 화면이 없을 때 선택 표시할 칸이다. INDEX_NONE이면 없다. 타일을 다시 만들지 않는다. */
	void SetExternalSelection(int32 InSlotIndex);

	/** 화면 위치 아래의 칸 번호다. 격자 밖이면 INDEX_NONE이다. */
	int32 GetSlotAtScreenPosition(const FVector2D& ScreenPosition) const { return GetSlotAt(GetCachedGeometry(), ScreenPosition); }

	/**
	 * 상자·시체 내용으로 다시 그린다. 이 격자는 그 뒤로 컨테이너 격자로 동작한다(놓으면 넣기).
	 * Viewer가 정체를 모르는 아이템은 가려서 그린다.
	 */
	void RefreshContainer(const UPDLootContainerComponent& LootContainer, const APlayerState* Viewer, float InCellSize);

	/**
	 * 개인 창고 내용으로 다시 그린다. 이 격자는 그 뒤로 외부 격자로 동작한다(놓으면 넣기·창고 안 정리).
	 * Filter가 있으면 이름이 맞는 아이템만 앞에서부터 모아 그린다(검색 보기). 타일은 실제 슬롯 번호를 갖고,
	 * 검색 보기에서 놓으면 빈 칸에 자동으로 넣으며 창고 안 자리 옮기기는 하지 않는다. 맞은 개수를 돌려준다.
	 */
	int32 RefreshStash(const UPDInventoryComponent& Inventory, float InCellSize, const FString& Filter = FString());

	/** 한 줄의 칸 수를 정한다. 0이면 설정(GridColumns)을 쓴다. 다음 Refresh부터 적용된다. */
	void SetColumnOverride(int32 InColumns) { ColumnOverride = FMath::Max(InColumns, 0); }
	int32 GetColumns() const { return Columns; }

	/** 검색 보기 중이다. 화면은 이때 창고 안 자리 옮기기를 막는다. */
	bool IsFilteredView() const { return bFilteredView; }

	/** 타일의 선택 표시만 다시 그린다. 타일을 새로 만들지 않아 누르고 있는 타일의 끌기가 끊기지 않는다. */
	void RefreshSelection();

	/** 마우스 커서 아래 슬롯을 실제 배치 좌표로 찾는다. */
	int32 GetSlotUnderCursor() const;

protected:
	virtual void NativeConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragEnter(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual void NativeOnDragLeave(const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual bool NativeOnDragOver(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> SizeBox_Grid;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> Canvas_Cells;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Border_HitTest;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> Canvas_Items;

	/** 놓을 자리 미리보기다. 놓을 수 있는지는 테마의 Positive·Negative 색을 비치게 칠한다. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Image_Preview;

private:
	bool bInvalidDropPreview = false;
	friend class FPDLootPresentationTest;
	friend class FPDInventoryIncrementalTest;
	TWeakObjectPtr<const UObject> LootPresentationContext;
	TMap<FGuid, double> DiscoveryStarts;
	/** 몸에 지닌 칸(가방·배낭) 중 FirstSlot부터 DisplayCount칸을 그린다. DisplayCount가 0이면 칸 수 제한이 없다. */
	void RefreshCarriedRange(const UPDInventoryComponent& Inventory, float InCellSize, int32 FirstSlot, int32 DisplayCount,
		const TMap<int32, int32>* ReservedQuantities);

	/** 칸 수와 크기가 달라졌을 때만 배경 배치를 맞춘다. 타일 클래스가 없으면 null이다. */
	TSubclassOf<UPDInventoryItemWidget> PrepareRefresh(int32 InSlotCount, float InCellSize);
	void ReleaseItemTile(UPDInventoryItemWidget* Tile);

	/** 칸 수나 크기가 바뀌었을 때만 빈 칸을 다시 만든다. */
	void EnsureCells(int32 InSlotCount);
	void EnsurePreviewWidget();

	/** 커서 아래 슬롯이다. 격자 밖이나 없는 슬롯이면 INDEX_NONE이다. */
	int32 GetSlotAt(const FGeometry& InGeometry, const FVector2D& ScreenPosition) const;
	FVector2D GetSlotPosition(int32 SlotIndex) const;

	void UpdatePreview(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, const UPDInventoryDragDropOperation& Operation);
	void HidePreview();

	TWeakObjectPtr<UPDInventoryScreenWidget> Screen;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPDInventoryCellWidget>> CellWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPDInventoryItemWidget>> ItemWidgets;

	UPROPERTY(Transient)
	FUserWidgetPool ItemWidgetPool;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanelSlot> PreviewSlot;

	int32 SlotOffset = 0;
	int32 SlotCount = 0;
	int32 Columns = 1;
	int32 ColumnOverride = 0;

	/** 검색 보기에서 그린 칸 순서의 실제 슬롯 번호다. */
	bool bFilteredView = false;
	TArray<int32> DisplaySlots;

	FPDItemTileDrag ExternalDrag;
	FPDItemTileAction ExternalDoubleClick;
	FPDItemTileAction ExternalClick;
	int32 ExternalSelection = INDEX_NONE;

	/** 상자·시체 내용을 그리는 격자다. 놓으면 그 컨테이너에 넣는다. */
	bool bContainerGrid = false;
	bool bSafePocketGrid = false;
	float CellSize = 64.0f;
	int32 BuiltSlotCount = INDEX_NONE;
	int32 BuiltColumns = INDEX_NONE;
	float BuiltCellSize = -1.0f;
};
