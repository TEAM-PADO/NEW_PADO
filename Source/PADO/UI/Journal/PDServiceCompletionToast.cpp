// Copyright PADO. All Rights Reserved.
#include "UI/Journal/PDQuestFeedbackWidget.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Struct/PDItemInstance.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceItemData.h"
#include "GameFramework/PlayerController.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"

void UPDQuestFeedbackWidget::ServiceCompleted(const FPDServiceRequest& Request,const FPDServiceResult& Result)
{
	const bool bCraft=Request.Service==EPDServiceType::Craft || Request.Service==EPDServiceType::CoreCraft;
	if ((!bCraft && Request.Service!=EPDServiceType::Buy) || !Result.IsSuccess() || Request.RequestId<=0
		|| Request.RequestId!=Result.RequestId || Request.Service!=Result.Service || Request.Quantity<=0
		|| !Request.TargetId.IsValid() || PresentedServiceRequests.Contains(Request.RequestId)) return;
	if (PresentedServiceRequests.Num()>=128) PresentedServiceRequests.Reset();
	PresentedServiceRequests.Add(Request.RequestId);
	FPDServiceToastView Entry;
	Entry.Title=bCraft?NSLOCTEXT("PADO.ServiceToast","Crafted","제작 완료"):NSLOCTEXT("PADO.ServiceToast","Purchased","구매 완료");
	FPDItemInstance Item;Item.ItemId=Request.TargetId;Item.Quantity=Request.Quantity;
	const auto* Definition=PDInventoryUI::FindDefinition(this,Item);
	Entry.Name=PDInventoryUI::GetDisplayName(Definition,Item);
	Entry.Icon=PDItemPresentation::ResolveItemIcon(Definition);
	int64 Count=Request.Quantity;bool bCountKnown=!bCraft;
	const auto* Controller=GetOwningPlayer();
	const auto* Service=Controller?Controller->FindComponentByClass<UPDServiceComponent>():nullptr;
	if (bCraft && Service && Service->GetServiceItems())
	{
		TArray<FPDServiceItemData*> Items;Service->GetServiceItems()->GetAllRows(TEXT("Completion toast"),Items);
		for (const auto* Recipe:Items) if (Recipe && Recipe->ItemId==Request.TargetId && Recipe->CraftYield>0)
		{
			Count*=Recipe->CraftYield;bCountKnown=true;break;
		}
	}
	if (bCountKnown) Entry.Quantity=FText::Format(NSLOCTEXT("PADO.ServiceToast","Quantity","× {0}"),FText::AsNumber(Count));
	ServiceQueue.Add(MoveTemp(Entry));
	if (ServiceAge>=UPDUITheme::Get()->ServiceNoticeSeconds) ShowNextServiceToast();
}

void UPDQuestFeedbackWidget::ShowNextServiceToast()
{
	if (ServiceQueue.IsEmpty()) return;
	const auto Entry=ServiceQueue[0];ServiceQueue.RemoveAt(0);
	const auto Set=[this](const TCHAR* Name,const FText& Value)
	{ if(auto* Label=PDUIAuthored::Find<UCommonTextBlock>(*this,Name))Label->SetText(Value); };
	Set(TEXT("ServiceToastTitle"),Entry.Title);Set(TEXT("ServiceToastName"),Entry.Name);Set(TEXT("ServiceToastQuantity"),Entry.Quantity);
	if(auto* Image=PDUIAuthored::Find<UImage>(*this,TEXT("ServiceToastIcon")))
	{
		PDItemPresentation::SetItemIcon(*Image,Entry.Icon);
		Image->SetVisibility(Entry.Icon?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
	}
	ServiceAge=0.f;
	PaintToast(TEXT("ServiceToast"),0.f,UPDUITheme::Get()->ServiceNoticeSeconds);
}
