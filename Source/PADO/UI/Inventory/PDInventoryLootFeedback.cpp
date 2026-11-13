#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "CommonTextBlock.h"
#include "Components/ProgressBar.h"
#include "GameFramework/PlayerController.h"

void UPDInventoryScreenWidget::UpdateLootFeedback(float)
{
	if(auto* Journal=Cast<UPDButtonBase>(GetWidgetFromName(TEXT("Button_Journal"))))Journal->SetIsEnabled(!IsRequestPending());
	auto* Container=GetOpenedContainer();const auto* PC=GetOwningPlayer();
	const bool bLoot=Container && !IsStashOpen();
	if(auto* Size=GetWidgetFromName(TEXT("LootSearchBandSize")))Size->SetVisibility(bLoot?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
	if(auto* Band=GetWidgetFromName(TEXT("LootSearchBand")))Band->SetVisibility(bLoot?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
	if(!bLoot)return;
	FGuid Id;float Remaining=0;const bool bSearching=Container->GetRevealProgress(PC?PC->PlayerState:nullptr,Id,Remaining);
	if(auto* Text=Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("LootSearchLabel"))))
		Text->SetText(bSearching?NSLOCTEXT("PADO.Inventory","SearchingContainer","수색 중"):
			Container->GetEntries().IsEmpty()?NSLOCTEXT("PADO.Inventory","ContainerEmpty","비어 있음"):NSLOCTEXT("PADO.Inventory","SearchComplete","수색 완료"));
	if(auto* Bar=Cast<UProgressBar>(GetWidgetFromName(TEXT("LootSearchProgress"))))
	{
		Bar->SetVisibility(bSearching?ESlateVisibility::HitTestInvisible:ESlateVisibility::Hidden);
		Bar->SetPercent(bSearching?FMath::Clamp(1.f-Remaining/FMath::Max(.01f,Container->GetRevealSecondsPerItem()),0.f,1.f):1.f);
	}
	if(auto* Accent=GetWidgetFromName(TEXT("LootSearchAccent")))Accent->SetRenderOpacity(bSearching?.65f+.35f*FMath::Sin(float(FPlatformTime::Seconds()*5)):0.f);
}
