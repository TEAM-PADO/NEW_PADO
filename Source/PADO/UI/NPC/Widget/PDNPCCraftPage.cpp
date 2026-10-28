// Copyright PADO. All Rights Reserved.
#include "UI/NPC/Widget/PDNPCTradeWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/EditableTextBox.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/Service/PDServiceTradeBinding.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/PDUILog.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"

namespace
{
	FText UnlockText(const FPDServiceItemData& Item, const UDataTable* Quests)
	{
		TArray<FText> Titles;
		if (Quests) for (FName Id : Quests->GetRowNames())
		{
			const auto* Quest = Quests->FindRow<FPDServiceQuestData>(Id, TEXT("Craft unlock"), false);
			if (Quest && Quest->UnlockItems.Contains(Item.ItemId.GetTagName())) Titles.Add(UPDServiceViewModel::Text(*Quest->TitleKey.ToString()));
		}
		return Titles.IsEmpty() ? UPDServiceViewModel::Text(TEXT("Reject.Locked")) : FText::Format(UPDServiceViewModel::Text(TEXT("Craft.UnlockBy")), FText::Join(UPDServiceViewModel::Text(TEXT("Quest.Or")), Titles));
	}
}

void UPDNPCTradeWidget::BuildCraftPage()
{
	UPDServiceComponent* Service = ServiceBinding ? ServiceBinding->GetService() : nullptr;
	UPDInventoryComponent* Inventory = ServiceBinding ? ServiceBinding->GetInventory() : nullptr;
	const APDServiceNPC* NPC = ServiceBinding ? ServiceBinding->GetNPC() : nullptr;
	const UDataTable* Items = Service ? Service->GetServiceItems() : nullptr;
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	if (!Items || !Catalog || !NPC || !CraftViewClass) return;
	const bool bNewView = !CraftView || CraftView->GetClass() != CraftViewClass;
	if (bNewView) CraftView = CreateWidget<UUserWidget>(GetOwningPlayer(), CraftViewClass, TEXT("NPC_CraftView"));
	if (!CraftView) return;
	if (CraftView->GetParent() != PendingPage)
	{
		PendingPage->ClearChildren();
		PendingPage->AddChildToVerticalBox(CraftView);
	}
	const auto Find = [this](const TCHAR* Name) { return CraftView->GetWidgetFromName(Name); };
	UVerticalBox* Entries = Cast<UVerticalBox>(Find(TEXT("CraftEntries")));
	UVerticalBox* Materials = Cast<UVerticalBox>(Find(TEXT("CraftMaterials")));
	UTextBlock* Name = Cast<UTextBlock>(Find(TEXT("CraftName")));
	UTextBlock* Unlock = Cast<UTextBlock>(Find(TEXT("CraftUnlock")));
	UTextBlock* Output = Cast<UTextBlock>(Find(TEXT("CraftOutput")));
	UTextBlock* Maximum = Cast<UTextBlock>(Find(TEXT("CraftMaximum")));
	UTextBlock* RowTemplate = Cast<UTextBlock>(Find(TEXT("CraftRowTemplate")));
	UImage* Icon = Cast<UImage>(Find(TEXT("CraftIcon")));
	UEditableTextBox* Quantity = Cast<UEditableTextBox>(Find(TEXT("CraftQuantity")));
	UPDButtonBase* Minus = Cast<UPDButtonBase>(Find(TEXT("CraftMinusButton")));
	UPDButtonBase* Plus = Cast<UPDButtonBase>(Find(TEXT("CraftPlusButton")));
	UPDButtonBase* MaxButton = Cast<UPDButtonBase>(Find(TEXT("CraftMaxButton")));
	UPDButtonBase* Confirm = Cast<UPDButtonBase>(Find(TEXT("CraftConfirmButton")));
	UCommonTextBlock* Reason = Cast<UCommonTextBlock>(Find(TEXT("CraftActionReason")));
	if (!Entries || !Materials || !Name || !Unlock || !Output || !Maximum || !RowTemplate || !Icon || !Quantity || !Minus || !Plus || !MaxButton || !Confirm)
	{
		UE_LOG(LogPDUI, Error, TEXT("CraftViewClass is missing required named widgets. Check WBP_NPCCraftView."));
		return;
	}
	if (bNewView)
	{
		// Preserve each designer-authored button style when the common button constructs.
		for (UPDButtonBase* Button : {Minus, Plus, MaxButton, Confirm}) if (Button->GetStyle()) Button->SetPresentationStyle(Button->GetStyle()->GetClass());
		Minus->OnClicked().AddWeakLambda(this, [this] { CraftQuantity = FMath::Max(1, CraftQuantity - 1); Render(); });
		Plus->OnClicked().AddWeakLambda(this, [this] { CraftQuantity = FMath::Min(CraftMaximum, CraftQuantity + 1); Render(); });
		MaxButton->OnClicked().AddWeakLambda(this, [this] { CraftQuantity = FMath::Max(1, CraftMaximum); Render(); });
		Confirm->OnClicked().AddWeakLambda(this, [this] { if (ServiceBinding && !IsBusy() && !bServiceLocked && CraftQuantity <= CraftMaximum) ServiceBinding->Craft(SelectedCraftItem, ActiveTab == EPDServiceTab::CoreCraft); });
		Quantity->OnTextCommitted.AddDynamic(this, &ThisClass::HandleCraftQuantityCommitted);
	}
	if (Reason) { Reason->SetText(FText::GetEmpty()); Reason->SetVisibility(ESlateVisibility::Collapsed); }
	TArray<const FPDServiceItemData*> Recipes;
	for (FName Id : Items->GetRowNames())
	{
		const auto* Row = Items->FindRow<FPDServiceItemData>(Id, TEXT("Craft UI"), false);
		if (Row && Row->CraftNPC == NPC->GetDataHandle().RowName && Row->CraftYield > 0 && Catalog->FindDefinition(Row->ItemId)) Recipes.Add(Row);
	}
	Recipes.StableSort([this](const FPDServiceItemData& A, const FPDServiceItemData& B) { return ServiceBinding->IsUnlocked(A) && !ServiceBinding->IsUnlocked(B); });
	Entries->ClearChildren();
	Materials->ClearChildren();
	if (Recipes.IsEmpty())
	{
		Name->SetText(UPDServiceViewModel::Text(TEXT("Craft.Unavailable")));
		CraftMaximum = 0;
		Confirm->SetIsEnabled(false);
		Minus->SetIsEnabled(false); Plus->SetIsEnabled(false); MaxButton->SetIsEnabled(false); Quantity->SetIsEnabled(false);
		Icon->SetVisibility(ESlateVisibility::Collapsed); Unlock->SetVisibility(ESlateVisibility::Collapsed);
		Output->SetText(FText::GetEmpty()); Maximum->SetText(FText::GetEmpty());
		return;
	}
	if (!Recipes.ContainsByPredicate([this](const FPDServiceItemData* Row) { return Row->ItemId == SelectedCraftItem; })) { SelectedCraftItem = Recipes[0]->ItemId; CraftQuantity = 1; }
	const FPDServiceItemData* Selected = nullptr;
	for (const FPDServiceItemData* Row : Recipes)
	{
		const FGameplayTag Id = Row->ItemId;
		UPDButtonBase* Button = AddListEntry(Entries, Catalog->FindDefinition(Id)->DisplayName,
			ServiceBinding->IsUnlocked(*Row) ? FText::GetEmpty() : UnlockText(*Row, Service->GetServiceQuests()),
			[this, Id] { SelectedCraftItem = Id; CraftQuantity = 1; Render(); }, !ServiceBinding->IsUnlocked(*Row));
		if (Button)
		{
			Button->SetIsSelectable(true); Button->SetIsToggleable(true); Button->SetIsSelected(Id == SelectedCraftItem, false); Button->SetIsEnabled(!IsBusy());
		}
		if (Id == SelectedCraftItem) Selected = Row;
	}
	if (!Selected) return;
	const UPDItemDefinition* Definition = Catalog->FindDefinition(Selected->ItemId);
	const bool bUnlocked = ServiceBinding->IsUnlocked(*Selected);
	int64 MaxCraft = Definition->MaxStackSize > 0 ? FMath::Min<int64>(MAX_int32 / Selected->CraftYield, static_cast<int64>(Definition->MaxStackSize) * 256 / Selected->CraftYield) : 0;
	for (const auto& Ingredient : Selected->Materials)
	{
		if (Ingredient.Count <= 0 || !Catalog->FindDefinition(Ingredient.ItemId)) { MaxCraft = 0; break; }
		const int64 Owned = static_cast<int64>(Inventory->CountByItemId(Ingredient.ItemId)) + Inventory->CountInStash(Ingredient.ItemId);
		MaxCraft = FMath::Min(MaxCraft, FMath::Min<int64>(Owned / Ingredient.Count, MAX_int32 / Ingredient.Count));
	}
	if (Selected->Materials.IsEmpty() || !bUnlocked) MaxCraft = 0;
	// Existing service contract accepts one crafting operation per request.
	CraftMaximum = FMath::Min(static_cast<int32>(MaxCraft), 1);
	CraftQuantity = FMath::Clamp(CraftQuantity, 1, FMath::Max(1, CraftMaximum));
	Name->SetText(Definition->DisplayName);
	Icon->SetBrushFromTexture(Definition->Icon);
	Icon->SetVisibility(Definition->Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UWidget* IconHost = Find(TEXT("CraftIconSize"))) IconHost->SetVisibility(Definition->Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	Unlock->SetText(bUnlocked ? FText::GetEmpty() : UnlockText(*Selected, Service->GetServiceQuests()));
	Unlock->SetVisibility(bUnlocked ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	for (const auto& Ingredient : Selected->Materials)
	{
		const auto* Material = Catalog->FindDefinition(Ingredient.ItemId);
		const int64 Required = static_cast<int64>(Ingredient.Count) * CraftQuantity;
		const int64 Owned = static_cast<int64>(Inventory->CountByItemId(Ingredient.ItemId)) + Inventory->CountInStash(Ingredient.ItemId);
		AddText(Materials, FText::Format(UPDServiceViewModel::Text(TEXT("Craft.Material")), Material ? Material->DisplayName : FText::FromName(Ingredient.ItemId.GetTagName()), FText::AsNumber(Inventory->CountByItemId(Ingredient.ItemId)), FText::AsNumber(Inventory->CountInStash(Ingredient.ItemId)), FText::AsNumber(Required)), false, false, Owned < Required ? FName(TEXT("RowNegative")) : NAME_None);
	}
	Output->SetText(FText::Format(NSLOCTEXT("PADO.NPC", "CraftBatchOutput", "제작 {0}회 · 결과 {1}개"), FText::AsNumber(CraftQuantity), FText::AsNumber(static_cast<int64>(Selected->CraftYield) * CraftQuantity)));
	Maximum->SetText(FText::Format(NSLOCTEXT("PADO.NPC", "CraftMaterialMaximum", "재료 기준 최대 {0}회 · 결과물 공간은 제작 시 확인"), FText::AsNumber(CraftMaximum)));
	Quantity->SetText(FText::FromString(FString::FromInt(CraftQuantity)));
	Quantity->SetIsEnabled(!IsBusy() && MaxCraft > 0);
	Minus->SetIsEnabled(!IsBusy() && CraftQuantity > 1);
	Plus->SetIsEnabled(!IsBusy() && CraftQuantity < CraftMaximum);
	MaxButton->SetIsEnabled(!IsBusy() && CraftMaximum > 0);
	Confirm->SetIsEnabled(!IsBusy() && !bServiceLocked && bUnlocked && CraftMaximum >= CraftQuantity);
	if (Reason)
	{
		const TCHAR* ReasonKey = IsBusy() ? TEXT("Status.Pending") : bServiceLocked ? TEXT("Reject.ReadyLocked") : !bUnlocked ? TEXT("Reject.Locked") : CraftMaximum < CraftQuantity ? TEXT("Reject.NotEnoughItems") : nullptr;
		Reason->SetText(ReasonKey ? UPDServiceViewModel::Text(ReasonKey) : FText::GetEmpty());
		Reason->SetVisibility(ReasonKey ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}
