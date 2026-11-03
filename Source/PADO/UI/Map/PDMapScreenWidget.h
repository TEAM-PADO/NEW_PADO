// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "UI/PDActivatableWidget.h"
#include "PDMapScreenWidget.generated.h"

class UPDMapData;
class UTexture2D;
class UPDServiceComponent;
class UDataTable;
class UWidgetSwitcher;
class UScrollBox;
class UVerticalBox;
class UBorder;
class UCommonTextBlock;
class UPDButtonBase;
class UButton;
class APDRaidExtractionPoint;
struct FPDServiceRuntimeState;

struct FPDMapQuestEntry
{
	FText Title;
	TArray<FText> Objectives;
};

/**
 * 레이드 지도 화면입니다(UI 문서 §11·12). 내 위치·방향과 파티 핑(찍은 사람 색·이니셜)을 실제 좌표에 맞춰 그립니다.
 * 우클릭으로 내 핑을 찍고, 내 핑 자리를 다시 우클릭하면 취소합니다. 좌클릭 드래그로 옮기고 휠로 확대·축소합니다.
 * 상단 퀘스트 탭은 본인이 수락하고 아직 완료하지 않은 의뢰 이름과 목표를 보여 줍니다.
 * M·Tab·Esc로 닫습니다. 열려 있는 동안 UI 전용 입력으로 캐릭터 이동·사격·조준·상호작용을 막습니다.
 */
UCLASS()
class PADO_API UPDMapScreenWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDMapScreenWidget(const FObjectInitializer& ObjectInitializer);

	/** 휠 한 칸의 확대 비율입니다. */
	static constexpr float ZoomStep = 1.25f;
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Rendering",meta=(ClampMin="0.1",ClampMax="1")) float FitMargin=.9f;
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Rendering",meta=(ClampMin="1")) float PingSize=24.f;
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Rendering",meta=(ClampMin="1")) float GridStep=256.f;
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Rendering") FSlateFontInfo PingFont;
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Rendering") FLinearColor MarkerShadow=FLinearColor(0,0,0,.85f);
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Rendering",meta=(ClampMin="1")) float QuestScrollStep=48.f;
	/** Marker artwork, tint and dimensions are authored in the map WBP/materials. */
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Markers") FSlateBrush ExtractionMarkerBrush;
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Markers") FVector2D ExtractionLabelOffset = FVector2D::ZeroVector;
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Markers") FSlateBrush PlayerMarkerBrush;
	UPROPERTY(EditDefaultsOnly,Category="PADO|Map|Markers") FSlateBrush PlayerCenterBrush;

	/** 위젯 위치 ↔ 지도 이미지 픽셀입니다. */
	FVector2D LocalToImage(const FVector2D& Local) const;
	FVector2D ImageToLocal(const FVector2D& Pixel) const;
	/** 내 핑 가까이면 취소, 아니면 그 자리에 핑을 요청합니다. */
	void HandleRightClick(const FVector2D& Local);
	/** Local 아래의 지도 위치를 그대로 두고 확대·축소합니다. */
	void ZoomAt(const FVector2D& Local, float Steps);
	void PanBy(const FVector2D& LocalDelta);
	float GetZoom() const { return Zoom; }
	const UPDMapData* GetMap() const { return Map; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override { return const_cast<UPDMapScreenWidget*>(this); }
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual bool NativeOnHandleBackAction() override;

private:
	friend class FPDMapPingServerTest;
	friend class FPDMapQuestTabsTest;
	friend class FPDDesignDViewsTest;
	void UpdateMapGeometry(const FGeometry& Geometry) const;
	bool IsInsideMapArea(const FVector2D& Local) const;
	void RefreshQuestView();
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidgetSwitcher> BodySwitcher;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> MapViewport;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_NoMap;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_QuestEmpty;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> Text_Hint;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> Button_MapTab;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> Button_QuestTab;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Selected_MapTab;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidget> Selected_QuestTab;
	UFUNCTION() void HandleMapTabClicked();
	UFUNCTION() void HandleQuestTabClicked();
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UScrollBox> QuestScrollBox;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UVerticalBox> QuestList;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> QuestEntryTemplate;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UCommonTextBlock> ObjectiveTemplate;
	bool bControlsBound=false;
	void SelectTab(bool bQuests);
	void RefreshQuests();
	static TArray<FPDMapQuestEntry> BuildQuestEntries(const FPDServiceRuntimeState& State, const UDataTable* Table);
	bool bQuestTab = false;
	bool bQuestsAvailable = false;
	int64 QuestRevision = INDEX_NONE;
	TWeakObjectPtr<UPDServiceComponent> QuestService;
	TArray<FPDMapQuestEntry> QuestEntries;

	/** Image pixels → local units at the current zoom. Zoom 1 fits the whole image with a margin. */
	float GetScale() const;
	void ClampView();
	void SetMap(const UPDMapData* InMap);
	/** Ground height under a map position, so the ping keeps a real world location. */
	float FindGroundZ(const FVector2D& World, float FallbackZ) const;

	UPROPERTY(Transient)
	TObjectPtr<const UPDMapData> Map;
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> Image;
	FSlateBrush ImageBrush;
	TArray<TWeakObjectPtr<APDRaidExtractionPoint>> ExtractionPoints;
	float Zoom = 1.f;
	/** Image pixel shown at the centre of the widget. */
	FVector2D ViewCenter = FVector2D::ZeroVector;
	/** Last known widget size; mouse handlers and tests use it before the next paint. */
	mutable FVector2D ViewSize = FVector2D(1600.f, 900.f);
	mutable FVector2D ViewOrigin = FVector2D::ZeroVector;
	bool bDragging = false;
	int32 DragUserIndex = INDEX_NONE;
	FVector2D LastDragPosition = FVector2D::ZeroVector;
};
