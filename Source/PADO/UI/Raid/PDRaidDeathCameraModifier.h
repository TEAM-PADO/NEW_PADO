// Copyright PADO. All Rights Reserved.

#pragma once

#include "Camera/CameraModifier.h"
#include "PDRaidDeathCameraModifier.generated.h"

/** Keeps the last local view visible during the death card, even after the server selects a teammate. */
UCLASS()
class UPDRaidDeathCameraModifier final : public UCameraModifier
{
	GENERATED_BODY()

public:
	UPDRaidDeathCameraModifier();
	void HoldLastView();
	void ReleaseView();
	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;

private:
	FVector HeldLocation = FVector::ZeroVector;
	FRotator HeldRotation = FRotator::ZeroRotator;
	float HeldFOV = 90.0f;
};
