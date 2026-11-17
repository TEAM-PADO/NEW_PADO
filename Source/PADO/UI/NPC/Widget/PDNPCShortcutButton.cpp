// Copyright PADO. All Rights Reserved.
#include "UI/NPC/Widget/PDNPCShortcutButton.h"

#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"

void UPDNPCShortcutButton::SetNPCSelected(const bool bInSelected)
{
	SetIsSelectable(false);
	SetSelectedInternal(bInSelected, false, false);
}

void UPDNPCShortcutButton::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (Image_Portrait && PortraitTexture)
		if (UMaterialInstanceDynamic* Material = Image_Portrait->GetDynamicMaterial())
			Material->SetTextureParameterValue(TEXT("Portrait"), PortraitTexture);
}
