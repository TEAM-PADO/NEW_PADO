// Copyright PADO. All Rights Reserved.

#include "UI/Loading/PDLoadingScreenWidget.h"

#include "UI/Common/PDUIAuthoredLayout.h"
#include "CommonTextBlock.h"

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
	return Super::RebuildWidget();
}
