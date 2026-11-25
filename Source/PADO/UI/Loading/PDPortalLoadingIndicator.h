// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "UI/Common/PDUIChrome.h"
#include "PDPortalLoadingIndicator.generated.h"

class SPDPortalLoadingIndicator;

/** Lightweight portal glyph shared by travel and participant-wait screens. */
UCLASS()
class PADO_API UPDPortalLoadingIndicator : public UWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Portal", meta = (ClampMin = "24", ClampMax = "256"))
	float SymbolSize = 88.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Portal")
	FLinearColor PortalColor = FLinearColor::White;

	/** None uses the color set on this WBP instance. */
	UPROPERTY(EditAnywhere, Category = "Portal")
	EPDUIChromeColor ColorRole = EPDUIChromeColor::None;

	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void ApplyAppearance();
	TSharedPtr<SPDPortalLoadingIndicator> Portal;
};
