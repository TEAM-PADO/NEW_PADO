// Copyright PADO. All Rights Reserved.
#include "UI/NPC/PDNPCButtonStyle.h"
#include "Brushes/SlateRoundedBoxBrush.h"

UPDNPCButtonStyle::UPDNPCButtonStyle()
{
	bSingleMaterial = false;
	const FLinearColor Border(.42f, .39f, .33f, 1.f);
	const FLinearColor Accent(.80f, .46f, .12f, 1.f);
	NormalBase = FSlateRoundedBoxBrush(FLinearColor(.045f, .042f, .037f, .96f), 0.f, Border, 1.f);
	NormalHovered = FSlateRoundedBoxBrush(FLinearColor(.11f, .095f, .07f, 1.f), 0.f, Accent, 1.5f);
	NormalPressed = FSlateRoundedBoxBrush(FLinearColor(.18f, .12f, .055f, 1.f), 0.f, Accent, 2.f);
	SelectedBase = FSlateRoundedBoxBrush(FLinearColor(.20f, .12f, .04f, 1.f), 0.f, Accent, 2.f);
	SelectedHovered = FSlateRoundedBoxBrush(FLinearColor(.26f, .16f, .06f, 1.f), 0.f, Accent, 2.f);
	SelectedPressed = SelectedHovered;
	Disabled = FSlateRoundedBoxBrush(FLinearColor(.035f, .035f, .035f, .8f), 0.f, FLinearColor(.20f, .20f, .20f, .8f), 1.f);
	ButtonPadding = FMargin(12.f, 8.f);
	MinHeight = 46;
}

UPDNPCPrimaryButtonStyle::UPDNPCPrimaryButtonStyle()
{
	NormalBase = SelectedBase;
	NormalHovered = SelectedHovered;
	NormalPressed = SelectedPressed;
}
