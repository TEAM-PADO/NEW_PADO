#pragma once
#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "PDMapStylePreviewWidget.generated.h"

class UPDMapStyle;
struct FPDMapMarkerStyle;

UENUM(BlueprintType)
enum class EPDMapMarkerType : uint8 { Teammate, Ping, Extraction, Player, PlayerCenter };

/** A designer-visible marker using the exact same data and renderer as the live map. */
UCLASS(meta=(DisplayName="PADO Map Style Preview"))
class PADO_API UPDMapStylePreviewWidget : public UWidget
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Style") EPDMapMarkerType MarkerType = EPDMapMarkerType::Ping;
	/** Empty inherits the enclosing map screen's style. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Style") TObjectPtr<UPDMapStyle> StyleOverride;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Style") bool bPreviewOwner = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Style") bool bShowLabel = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Style") FText PreviewLabel;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Map Style") float PreviewHeadingDegrees = 0.f;
	const FPDMapMarkerStyle* GetMarkerStyle() const;
	FLinearColor GetParticipantColor() const;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
