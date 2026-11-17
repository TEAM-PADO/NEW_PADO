// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDButtonBase.h"
#include "PDNPCShortcutButton.generated.h"

class UImage;
class UTexture2D;

/** A station shortcut's portrait is authored per NPC; selection and activation remain CommonUI actions. */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDNPCShortcutButton : public UPDButtonBase
{
	GENERATED_BODY()

public:
	/** Only the bound service selects a portrait; clicks must not toggle the displayed NPC. */
	void SetNPCSelected(bool bInSelected);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|NPC|Presentation")
	TObjectPtr<UTexture2D> PortraitTexture;

protected:
	virtual void NativePreConstruct() override;

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_Portrait;
};
