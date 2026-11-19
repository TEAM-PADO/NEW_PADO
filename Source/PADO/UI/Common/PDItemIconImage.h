// Copyright PADO. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Components/Image.h"
#include "PDItemIconImage.generated.h"

/** Shared item artwork primitive. Containers retain their own layout, frame and count labels. */
UCLASS(meta=(DisplayName="PADO Item Icon"))
class PADO_API UPDItemIconImage : public UImage
{
	GENERATED_BODY()
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
