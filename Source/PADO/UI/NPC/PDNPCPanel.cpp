// Copyright PADO. All Rights Reserved.
#include "UI/NPC/PDNPCPanel.h"
#include "Brushes/SlateRoundedBoxBrush.h"

UPDNPCPanel::UPDNPCPanel()
{
	SetBrush(FSlateRoundedBoxBrush(FLinearColor(.07f, .065f, .055f, .98f), 0.f, FLinearColor(.42f, .39f, .33f, 1.f), 1.5f));
	SetBrushColor(FLinearColor::White);
	SetPadding(FMargin(14.f));
}
