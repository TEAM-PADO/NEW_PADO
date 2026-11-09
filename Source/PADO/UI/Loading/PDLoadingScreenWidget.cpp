// Copyright PADO. All Rights Reserved.

#include "UI/Loading/PDLoadingScreenWidget.h"

#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Raid/PDRaidResultWidget.h"
#include "CommonTextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"

namespace PDLoadingScreenWidget
{
	const TCHAR* const TableId = TEXT("/Game/PADO/UI/Localization/ST_Loading.ST_Loading");

}

FText UPDLoadingScreenWidget::Text(const TCHAR* Key)
{
	return FText::FromStringTable(PDLoadingScreenWidget::TableId, Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}

void UPDLoadingScreenWidget::SetDestinationText(const FText& InText)
{
	DestinationText = InText;
	if (TitleText)
	{
		TitleText->SetText(InText);
	}
}

TSharedRef<SWidget> UPDLoadingScreenWidget::RebuildWidget()
{
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Loading/WBP_LoadingScreen.WBP_LoadingScreen_C"));
	TitleText=PDUIAuthored::Find<UCommonTextBlock>(*this,TEXT("TitleText"));
	if (TitleText) TitleText->SetText(DestinationText.IsEmpty()?Text(TEXT("Loading.Default")):DestinationText);
	const TSharedRef<SWidget> Layout = Super::RebuildWidget();
	const TSharedRef<SOverlay> Overlay = SNew(SOverlay)
		+ SOverlay::Slot()[Layout]
		+ SOverlay::Slot()[SAssignNew(RaidResultSlot, SBox).Visibility(EVisibility::HitTestInvisible)];
	RefreshRaidResultSlot();
	return Overlay;
}

void UPDLoadingScreenWidget::SetRaidResult(TOptional<bool> bExtracted)
{
	if (!bExtracted.IsSet())
	{
		RaidResultCard = nullptr;
	}
	else
	{
		if (!RaidResultCard)
		{
			if (const auto ResultClass = UPDRaidResultWidget::GetPresentationClass())
			{
				RaidResultCard = CreateWidget<UPDRaidResultWidget>(this, ResultClass);
			}
		}
		if (RaidResultCard)
		{
			RaidResultCard->SetupForLoading(bExtracted.GetValue());
		}
	}
	RefreshRaidResultSlot();
}

void UPDLoadingScreenWidget::RefreshRaidResultSlot()
{
	if (RaidResultSlot)
	{
		RaidResultSlot->SetContent(RaidResultCard ? RaidResultCard->TakeWidget() : SNullWidget::NullWidget);
	}
}

void UPDLoadingScreenWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	RaidResultSlot.Reset();
}
