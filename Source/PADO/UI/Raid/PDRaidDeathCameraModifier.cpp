// Copyright PADO. All Rights Reserved.

#include "UI/Raid/PDRaidDeathCameraModifier.h"

#include "Camera/PlayerCameraManager.h"

UPDRaidDeathCameraModifier::UPDRaidDeathCameraModifier()
{
	Priority = 255;
}

void UPDRaidDeathCameraModifier::HoldLastView(bool bInGrayscale)
{
	const FMinimalViewInfo& View = CameraOwner->GetCameraCacheView();
	HeldLocation = View.Location;
	HeldRotation = View.Rotation;
	HeldFOV = View.FOV;
	bGrayscale = bInGrayscale;
}

void UPDRaidDeathCameraModifier::ReleaseView()
{
	if (CameraOwner) CameraOwner->RemoveCameraModifier(this);
}

bool UPDRaidDeathCameraModifier::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	InOutPOV.Location = HeldLocation;
	InOutPOV.Rotation = HeldRotation;
	InOutPOV.FOV = HeldFOV;

	if (bGrayscale)
	{
		FPostProcessSettings Grayscale;
		Grayscale.bOverride_ColorSaturation = true;
		Grayscale.ColorSaturation = FVector4(0.0f, 0.0f, 0.0f, 1.0f);
		CameraOwner->AddCachedPPBlend(Grayscale, 1.0f, VTBlendOrder_Override);
	}
	return false;
}
