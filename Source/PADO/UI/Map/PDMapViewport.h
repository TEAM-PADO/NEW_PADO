#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/Object.h"
#include "PDMapViewport.generated.h"

class UPDMapScreenWidget;
class UPDMapData;
class UTexture2D;
class APDRaidExtractionPoint;
class APlayerState;
struct FPDRaidMapPosition;
class FReply;
struct FGeometry;
struct FPointerEvent;
class FWidgetStyle;
class FSlateWindowElementList;

/** Draws and handles input for the authored map area using a single viewport transform. */
UCLASS()
class UPDMapViewport : public UObject
{
	GENERATED_BODY()

public:
	void Initialize();
	void UpdateMapGeometry(const FGeometry& Geometry) const;
	bool IsInsideMapArea(const FVector2D& Local) const;
	void ClampView() const;
	void CancelDrag();
	void ClearDrag();
	void SetMap(const UPDMapData* InMap);
	const UPDMapData* GetMap() const { return Map; }
	float GetZoom() const { return Zoom; }
	FVector2D LocalToImage(const FVector2D& Local) const;
	FVector2D ImageToLocal(const FVector2D& Pixel) const;
	void HandleRightClick(const FVector2D& Local);
	void ZoomAt(const FVector2D& Local, float Steps);
	void PanBy(const FVector2D& LocalDelta);
	/** Center on the player, preserving the current scale unless an opening zoom is supplied. */
	bool FocusOnPlayer(TOptional<float> OpeningZoom = {});
	void ShowEntireMap();
	/** Remember the current view so the next opening in the same raid continues from it. */
	void SaveView();
	/** Restore the view saved earlier in this raid on this map. False on the first opening. */
	bool RestoreView();
	/** Ring the player arrow for a moment so it stands out when the map opens. */
	void StartPlayerHighlight();
	FReply OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);
	FReply OnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);
	FReply OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);
	FReply OnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);
	int32 Paint(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements,
		int32 BaseLayer, const FWidgetStyle& InWidgetStyle) const;

private:
	friend class FPDMapPingServerTest;
	friend class FPDMapQuestTabsTest;
	friend class FPDMapNavigationTest;
	friend class FPDMapStyleDesignerTest;
	friend class FPDDesignDViewsTest;
	const UPDMapScreenWidget& Screen() const;
	bool WorldToLocal(const FVector2D& World, FVector2D& OutLocal) const;
	bool ProjectTeammate(const FPDRaidMapPosition& Position, const APlayerState* Viewer, FVector2D& OutLocal) const;
	float GetScale() const;
	FVector2D RotateToDisplay(const FVector2D& Vector) const;
	FVector2D RotateFromDisplay(const FVector2D& Vector) const;
	FVector2D GetDisplayImageSize() const;
	float FindGroundZ(const FVector2D& World, float FallbackZ) const;
	UPROPERTY(Transient)
	TObjectPtr<const UPDMapData> Map;
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> Image;
	FSlateBrush ImageBrush;
	/** Solid disc for the inside of quest zone circles. */
	FSlateBrush ZoneFillBrush = []
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		Brush.OutlineSettings.Width = 0.f;
		return Brush;
	}();
	TArray<TWeakObjectPtr<APDRaidExtractionPoint>> ExtractionPoints;
	float Zoom = 1.f;
	bool bFitWholeMap = false;
	/** Rotation only: world +X (HUD north) points up without reflecting the texture. */
	FVector2D DisplayRotationCS = FVector2D(1., 0.);
	/** Image pixel shown at the centre; constrained again when paint/input geometry changes. */
	mutable FVector2D ViewCenter = FVector2D::ZeroVector;
	/** Last known widget size; mouse handlers and tests use it before the next paint. */
	mutable FVector2D ViewSize = FVector2D(1600.f, 900.f);
	mutable FVector2D ViewOrigin = FVector2D::ZeroVector;
	mutable TArray<FBox2D> OverlayBounds;
	bool bDragging = false;
	int32 DragUserIndex = INDEX_NONE;
	FVector2D LastDragPosition = FVector2D::ZeroVector;
	struct FSavedView
	{
		TWeakObjectPtr<const UWorld> World;
		TWeakObjectPtr<const UPDMapData> Map;
		FVector2D Center = FVector2D::ZeroVector;
		float Zoom = 1.f;
		bool bFitWholeMap = false;
	};
	/** CommonUI reuses the screen instance, so the last view survives closing within a raid. A new world forgets it. */
	TOptional<FSavedView> SavedView;
	/** FPlatformTime seconds when the player ring started. Negative when no ring is showing. */
	double PlayerHighlightStart = -1.0;
};
