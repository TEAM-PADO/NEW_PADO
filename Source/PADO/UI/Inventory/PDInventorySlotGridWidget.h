// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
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
struct FPDItemInstance;
class UPDInventoryDragDropOperation;
class UPDInventoryItemWidget;
class UPDInventoryScreenWidget;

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
class PADO_API UPDInventorySlotGridWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetScreen(UPDInventoryScreenWidget* InScreen);

	/** 인벤토리 내용으로 칸과 타일을 다시 그린다. */
	void Refresh(const UPDInventoryComponent& Inventory, float InCellSize);

	/**
	 * 상자·시체 내용으로 다시 그린다. 이 격자는 그 뒤로 컨테이너 격자로 동작한다(놓으면 넣기).
	 * Viewer가 정체를 모르는 아이템은 가려서 그린다.
	 */
	void RefreshContainer(const UPDLootContainerComponent& LootContainer, const APlayerState* Viewer, float InCellSize);

	/** 개인 창고 내용으로 다시 그린다. 이 격자는 그 뒤로 외부 격자로 동작한다(놓으면 넣기·창고 안 정리). */
	void RefreshStash(const UPDInventoryComponent& Inventory, float InCellSize);

	/** 타일의 선택 표시만 다시 그린다. 타일을 새로 만들지 않아 누르고 있는 타일의 끌기가 끊기지 않는다. */
	void RefreshSelection();

protected:
	virtual void NativeConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragEnter(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual void NativeOnDragLeave(const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual bool NativeOnDragOver(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> SizeBox_Grid;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> Canvas_Cells;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Border_HitTest;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> Canvas_Items;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Image_Preview;

	/** 놓을 수 있는 칸의 미리보기 색이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory")
	FLinearColor PreviewValidColor = FLinearColor(0.0f, 0.85f, 0.0f, 0.35f);

	/** 놓을 수 없는 칸의 미리보기 색이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|Inventory")
	FLinearColor PreviewInvalidColor = FLinearColor(0.85f, 0.0f, 0.0f, 0.35f);

private:
	/** 칸 수와 크기를 정하고 빈 칸을 맞춘 뒤 기존 타일을 지운다. 타일 클래스가 없으면 null이다. */
	TSubclassOf<UPDInventoryItemWidget> PrepareRefresh(const FPDItemContainer& Container, float InCellSize);
	UPDInventoryItemWidget* AddItemTile(TSubclassOf<UPDInventoryItemWidget> ItemClass, const FPDItemInstance& Item, int32 SlotIndex);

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
	TObjectPtr<UCanvasPanelSlot> PreviewSlot;

	int32 SlotCount = 0;
	int32 Columns = 1;

	/** 상자·시체 내용을 그리는 격자다. 놓으면 그 컨테이너에 넣는다. */
	bool bContainerGrid = false;
	float CellSize = 64.0f;
	int32 BuiltSlotCount = INDEX_NONE;
	int32 BuiltColumns = INDEX_NONE;
	float BuiltCellSize = -1.0f;
};
