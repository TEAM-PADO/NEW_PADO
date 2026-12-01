// Copyright PADO. All Rights Reserved.

#pragma once

#include "Camera/CameraModifier.h"
#include "PDRaidDeathCameraModifier.generated.h"

/** Keeps the last local raid camera pose while the server changes the actual view target. */
UCLASS()
class UPDRaidDeathCameraModifier final : public UCameraModifier
{
	GENERATED_BODY()

public:
	UPDRaidDeathCameraModifier();
	void HoldLastView(bool bInGrayscale = true);
	void ReleaseView();
	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;

private:
	FVector HeldLocation = FVector::ZeroVector;
	FRotator HeldRotation = FRotator::ZeroRotator;
	float HeldFOV = 90.0f;
	bool bGrayscale = false;
};
