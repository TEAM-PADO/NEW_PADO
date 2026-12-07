#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "PDMapStyle.generated.h"

/** All measurements are in the WBP's design units and follow its layout scale. */
USTRUCT(BlueprintType)
struct PADO_API FPDMapLabelStyle
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bVisible = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FSlateFontInfo Font;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Color = FLinearColor::Transparent;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bUseParticipantColor = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor ShadowColor = FLinearColor::Transparent;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D ShadowOffset = FVector2D::ZeroVector;
	/** Relative to the marker rectangle; (0.5,0.5) is its centre. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D Anchor = FVector2D(.5,.5);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D Alignment = FVector2D(.5,.5);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D Offset = FVector2D::ZeroVector;
};

USTRUCT(BlueprintType)
struct PADO_API FPDMapMarkerStyle
{
	GENERATED_BODY()
	FPDMapMarkerStyle()
	{
		Brush.DrawAs = BorderBrush.DrawAs = OwnerBorderBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
	}
	/** Brush image size, artwork and tint are used directly. No code supplies replacement artwork. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FSlateBrush Brush;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bUseParticipantColor = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RotationDegrees = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FSlateBrush BorderBrush;
	/** Optional replacement border for the local player's marker/ping. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FSlateBrush OwnerBorderBrush;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector2D BorderPadding = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FPDMapLabelStyle Label;
};

/** Shared visual data for the map's native drawing layer. Panels and list templates stay in WBP_MapScreen. */
UCLASS(BlueprintType)
class PADO_API UPDMapStyle : public UDataAsset
{
	GENERATED_BODY()
public:
	UPDMapStyle()
	{
		MissingImageBackground.DrawAs = ESlateBrushDrawType::NoDrawType;
		ZoneLabel.bVisible = true;
		ZoneLabel.Color = FLinearColor(.8714f, .8879f, .9047f, .85f);
		ZoneLabel.ShadowColor = FLinearColor(0.f, 0.f, 0.f, .8f);
		ZoneLabel.ShadowOffset = FVector2D(1.f, 1.f);
	}
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Image") FLinearColor MapImageTint = FLinearColor::Transparent;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Image") FSlateBrush MissingImageBackground;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Image") bool bShowMissingImageGrid = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Image", meta=(ClampMin="1")) float GridSpacing = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Image", meta=(ClampMin="0")) float GridThickness = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Image") FLinearColor GridColor = FLinearColor::Transparent;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle Teammate;
	/** 기절한 아군 자리다. 그림·크기·색은 Brush가 정한다. 비워 두면 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle DownedTeammate;
	/** 죽은 아군(시체) 자리다. 그림·크기·색은 Brush가 정한다. 비워 두면 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle DeadTeammate;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle Ping;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle Extraction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle CaveCharge;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle InstalledCaveCharge;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle Player;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Markers") FPDMapMarkerStyle PlayerCenter;
	/** Zone names written on the map image. An unset font uses the extraction label font. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Zones") FPDMapLabelStyle ZoneLabel;
	/** Circle around a zone that holds a target of an accepted quest. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Zones") FLinearColor QuestZoneColor = FLinearColor(1.f, .3278f, .0561f, .9f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Zones", meta=(ClampMin="0")) float QuestZoneThickness = 3.f;
	/** Fill alpha inside the quest circle, drawn as soft concentric rings. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Zones", meta=(ClampMin="0", ClampMax="1")) float QuestZoneFillAlpha = .12f;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
