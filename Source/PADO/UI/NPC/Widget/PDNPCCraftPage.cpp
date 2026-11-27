// Copyright PADO. All Rights Reserved.
#include "UI/NPC/Widget/PDNPCServicePages.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDNPCServiceItemWidget.h"
#include "UI/NPC/Widget/PDNPCMenuBookmark.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/WrapBox.h"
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
#include "UI/Inventory/PDItemPresentationData.h"
#include "Misc/ScopeExit.h"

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

void UPDNPCCraftPage::Refresh()
{
	const EPDServiceTab Tab = Screen().GetActiveTab();
	if (Screen().IsDialogShown() || (Tab != EPDServiceTab::Craft && Tab != EPDServiceTab::CoreCraft)) return;

	UPDServiceTradeBinding* Binding = GetServiceBinding();
	UPDServiceComponent* Service = Binding ? Binding->GetService() : nullptr;
	UPDInventoryComponent* Inventory = Binding ? Binding->GetInventory() : nullptr;
	const APDServiceNPC* NPC = Binding ? Binding->GetNPC() : nullptr;
	const UDataTable* Items = Service ? Service->GetServiceItems() : nullptr;
	const UPDItemCatalog* Catalog = Inventory ? Inventory->GetCatalog() : nullptr;
	if (!Items || !Catalog || !NPC || !Screen().CraftViewClass) return;
	const bool bNewView = !PageView || PageView->GetClass() != Screen().CraftViewClass;
	MountView(Screen().CraftViewClass);
	if (!PageView) return;
	AttachView();
	const auto Find = [this](const TCHAR* Name) { return PageView->GetWidgetFromName(Name); };
	if (Find(TEXT("CraftFixedActionDock")))
		if (auto* Slot = Cast<UVerticalBoxSlot>(PageView->Slot)) Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UVerticalBox* Entries = Cast<UVerticalBox>(Find(TEXT("CraftEntries")));
	UVerticalBox* Materials = Cast<UVerticalBox>(Find(TEXT("CraftMaterials")));
	UPanelWidget* RecipeSlots = Cast<UPanelWidget>(Find(TEXT("CraftItemSlots")));
	UPanelWidget* MaterialSlots = Cast<UPanelWidget>(Find(TEXT("CraftMaterialSlots")));
	UPanelWidget* ResultSlots = Cast<UPanelWidget>(Find(TEXT("CraftResultSlots")));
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
		UE_LOG(LogPDUI, Error, TEXT("CraftViewClass is missing required named widgets."));
		return;
	}
	if (bNewView)
	{
		Minus->OnClicked().AddWeakLambda(this, [this] { CraftQuantity = FMath::Max(1, CraftQuantity - 1); Refresh(); NotifyPresentationChanged(); });
		Plus->OnClicked().AddWeakLambda(this, [this] { CraftQuantity = FMath::Min(CraftMaximum, CraftQuantity + 1); Refresh(); NotifyPresentationChanged(); });
		MaxButton->OnClicked().AddWeakLambda(this, [this] { CraftQuantity = FMath::Max(1, CraftMaximum); Refresh(); NotifyPresentationChanged(); });
		Confirm->OnClicked().AddWeakLambda(this, [this] { if (GetServiceBinding() && !Screen().IsBusy() && !Screen().IsServiceLocked() && CraftQuantity <= CraftMaximum) GetServiceBinding()->Craft(SelectedCraftItem, Screen().GetActiveTab() == EPDServiceTab::CoreCraft, CraftQuantity); });
		Quantity->OnTextCommitted.AddDynamic(this, &ThisClass::HandleCraftQuantityCommitted);
	}
	if (Reason) { Reason->SetText(FText::GetEmpty()); Reason->SetVisibility(ESlateVisibility::Collapsed); }
	if (UWidget* Band = Find(TEXT("CraftActionReasonBand"))) Band->SetVisibility(ESlateVisibility::Collapsed);
	TArray<const FPDServiceItemData*> Recipes;
	for (FName Id : Items->GetRowNames())
	{
		const auto* Row = Items->FindRow<FPDServiceItemData>(Id, TEXT("Craft UI"), false);
		if (Row && Row->CraftNPC == NPC->GetDataHandle().RowName && Row->CraftYield > 0 && Catalog->FindDefinition(Row->ItemId)) Recipes.Add(Row);
	}
	Recipes.StableSort([Binding](const FPDServiceItemData& A, const FPDServiceItemData& B) { return Binding->IsUnlocked(A) && !Binding->IsUnlocked(B); });
	if (auto* Count = Cast<UCommonTextBlock>(Find(TEXT("CraftRecipeCount"))))
		Count->SetText(FText::Format(NSLOCTEXT("PADO.NPC", "CraftRecipeCount", "전체 {0}개"), FText::AsNumber(Recipes.Num())));
	BeginRows({Entries, Materials, RecipeSlots, MaterialSlots, ResultSlots});
	ON_SCOPE_EXIT { EndRows(); };
	if (Recipes.IsEmpty())
	{
		ResetSelection();
		Name->SetText(UPDServiceViewModel::Text(TEXT("Craft.Unavailable")));
		Quantity->SetText(FText::AsNumber(1));
		Confirm->SetIsEnabled(false);
		Minus->SetIsEnabled(false); Plus->SetIsEnabled(false); MaxButton->SetIsEnabled(false); Quantity->SetIsEnabled(false);
		Icon->SetVisibility(ESlateVisibility::Collapsed); Unlock->SetVisibility(ESlateVisibility::Collapsed);
		Output->SetText(FText::GetEmpty()); Maximum->SetText(FText::GetEmpty());
		if (auto* Hero = Cast<UImage>(Find(TEXT("CraftHeroImage")))) { Hero->SetBrushFromTexture(nullptr); Hero->SetVisibility(ESlateVisibility::Collapsed); }
		if (UWidget* HeroHost = Find(TEXT("CraftHeroSize"))) HeroHost->SetVisibility(ESlateVisibility::Collapsed);
		if (auto* Category = Cast<UCommonTextBlock>(Find(TEXT("CraftCategory")))) Category->SetText(FText::GetEmpty());
		for (const TCHAR* Key : {TEXT("CraftDescription"), TEXT("CraftAttributes")})
			if (auto* Text = Cast<UCommonTextBlock>(Find(Key))) { Text->SetText(FText::GetEmpty()); Text->SetVisibility(ESlateVisibility::Collapsed); }
		if (auto* Owned = Cast<UCommonTextBlock>(Find(TEXT("CraftOwned")))) Owned->SetText(FText::GetEmpty());
		return;
	}
	if (!Recipes.ContainsByPredicate([this](const FPDServiceItemData* Row) { return Row->ItemId == SelectedCraftItem; })) { SelectedCraftItem = Recipes[0]->ItemId; CraftQuantity = 1; }
	const FPDServiceItemData* Selected = nullptr;
	const FText MissingMaterials = UPDServiceViewModel::Text(TEXT("Reject.NotEnoughItems"));
	for (const FPDServiceItemData* Row : Recipes)
	{
		const FGameplayTag Id = Row->ItemId;
		const bool bRecipeLocked = !Binding->IsUnlocked(*Row);
		const bool bMissingMaterials = !bRecipeLocked && Row->Materials.ContainsByPredicate([Inventory](const FPDServiceIngredient& Ingredient)
		{
			return Inventory->CountIncludingStash(Ingredient.ItemId) < Ingredient.Count;
		});
		const FText ShortageHint = bMissingMaterials ? MissingMaterials : FText::GetEmpty();
		const auto SelectRecipe = [this, Id] { SelectedCraftItem = Id; CraftQuantity = 1; Refresh(); NotifyPresentationChanged(); };
		UPDButtonBase* Button = nullptr;
		if (RecipeSlots)
		{
			if (auto* Prototype = Cast<UPDNPCServiceItemWidget>(Find(TEXT("CraftRecipePrototype"))))
			{
				auto* Card = Cast<UPDNPCServiceItemWidget>(UseRow(RecipeSlots, Prototype->GetClass(), Id.GetTagName()));
				if (!Card) continue;
				Card->Configure(*Catalog->FindDefinition(Id), FText::AsNumber(Row->CraftYield), FText::GetEmpty(), false, bRecipeLocked);
				Card->SetCraftMaterialShortage(ShortageHint);
				Button = Card;
			}
			else Button = AddItemSlot(RecipeSlots, Catalog->FindDefinition(Id), FText::AsNumber(Row->CraftYield), ShortageHint, bMissingMaterials, bRecipeLocked);
		}
		else Button = AddListEntry(Entries, Catalog->FindDefinition(Id)->DisplayName,
			bRecipeLocked ? UnlockText(*Row, Service->GetServiceQuests()) : ShortageHint, SelectRecipe, bRecipeLocked);
		if (Button)
		{
			BindRowAction(*Button, SelectRecipe);
			Button->SetIsSelectable(true); Button->SetIsToggleable(true); Button->SetIsSelected(Id == SelectedCraftItem, false); Button->SetIsEnabled(!Screen().IsBusy());
		}
		if (Id == SelectedCraftItem) Selected = Row;
	}
	if (!Selected) return;
	const UPDItemDefinition* Definition = Catalog->FindDefinition(Selected->ItemId);
	const bool bUnlocked = Binding->IsUnlocked(*Selected);
	int64 MaxCraft = Definition->MaxStackSize > 0 ? FMath::Min<int64>(MAX_int32 / Selected->CraftYield, static_cast<int64>(Definition->MaxStackSize) * 256 / Selected->CraftYield) : 0;
	for (const auto& Ingredient : Selected->Materials)
	{
		if (Ingredient.Count <= 0 || !Catalog->FindDefinition(Ingredient.ItemId)) { MaxCraft = 0; break; }
		const int64 Owned = static_cast<int64>(Inventory->CountByItemId(Ingredient.ItemId)) + Inventory->CountInStash(Ingredient.ItemId);
		MaxCraft = FMath::Min(MaxCraft, FMath::Min<int64>(Owned / Ingredient.Count, MAX_int32 / Ingredient.Count));
	}
	if (Selected->Materials.IsEmpty() || !bUnlocked) MaxCraft = 0;
	CraftMaximum = static_cast<int32>(MaxCraft);
	CraftQuantity = FMath::Clamp(CraftQuantity, 1, FMath::Max(1, CraftMaximum));
	Name->SetText(Definition->DisplayName);
	if (auto* Category = Cast<UCommonTextBlock>(Find(TEXT("CraftCategory")))) Category->SetText(PDItemPresentation::MakeCategory(Definition));
	FPDItemInstance Preview;
	Preview.ItemId = Selected->ItemId;
	Preview.Quantity = 1;
	const FPDItemTooltipData Summary = PDItemPresentation::MakeTooltip(&Screen(), Preview);
	for (const auto& Field : {TPair<const TCHAR*, FText>(TEXT("CraftDescription"), Summary.Description), TPair<const TCHAR*, FText>(TEXT("CraftAttributes"), Summary.EquipmentStats)})
		if (auto* Text = Cast<UCommonTextBlock>(Find(Field.Key)))
		{
			Text->SetText(Field.Value);
			Text->SetVisibility(Field.Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
	if (auto* Hero = Cast<UImage>(Find(TEXT("CraftHeroImage")))) PDItemPresentation::SetItemIcon(*Hero, PDItemPresentation::ResolveItemIcon(Definition));
	if (UWidget* HeroHost = Find(TEXT("CraftHeroSize"))) HeroHost->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (auto* Owned = Cast<UCommonTextBlock>(Find(TEXT("CraftOwned"))))
		Owned->SetText(FText::Format(NSLOCTEXT("PADO.NPC", "CraftOwnedCounts", "창고 {0}  ·  휴대 {1}"), FText::AsNumber(Inventory->CountInStash(Selected->ItemId)), FText::AsNumber(Inventory->CountByItemId(Selected->ItemId))));
	PDItemPresentation::SetItemIcon(*Icon, PDItemPresentation::ResolveItemIcon(Definition));
	Icon->SetVisibility(!ResultSlots && Definition->Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (UWidget* IconHost = Find(TEXT("CraftIconSize"))) IconHost->SetVisibility(!ResultSlots && Definition->Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (ResultSlots) AddItemSlot(ResultSlots, Definition, FText::AsNumber(static_cast<int64>(Selected->CraftYield) * CraftQuantity));
	Unlock->SetText(bUnlocked ? FText::GetEmpty() : UnlockText(*Selected, Service->GetServiceQuests()));
	Unlock->SetVisibility(bUnlocked ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	for (const auto& Ingredient : Selected->Materials)
	{
		const auto* Material = Catalog->FindDefinition(Ingredient.ItemId);
		const int64 Required = static_cast<int64>(Ingredient.Count) * CraftQuantity;
		const int64 Owned = static_cast<int64>(Inventory->CountByItemId(Ingredient.ItemId)) + Inventory->CountInStash(Ingredient.ItemId);
		if (MaterialSlots && Material)
		{
			const FText Count = FText::Format(NSLOCTEXT("PADO.NPC", "ServiceOwnedRequired", "{0} / {1}"), FText::AsNumber(Owned), FText::AsNumber(Required));
			const FText Status = Owned < Required
				? FText::Format(NSLOCTEXT("PADO.NPC", "ServiceItemShortage", "{0}개 부족"), FText::AsNumber(Required - Owned))
				: NSLOCTEXT("PADO.NPC", "ServiceItemEnough", "충족");
			if (auto* Prototype = Cast<UUserWidget>(Find(TEXT("CraftMaterialRowPrototype")))) AddMaterialRow(MaterialSlots, Prototype, Material, Count, Owned < Required);
			else AddItemSlot(MaterialSlots, Material, Count, Status, Owned < Required);
		}
		else AddText(Materials, FText::Format(UPDServiceViewModel::Text(TEXT("Craft.Material")), Material ? Material->DisplayName : FText::FromName(Ingredient.ItemId.GetTagName()), FText::AsNumber(Inventory->CountByItemId(Ingredient.ItemId)), FText::AsNumber(Inventory->CountInStash(Ingredient.ItemId)), FText::AsNumber(Required)), false, false, Owned < Required ? FName(TEXT("RowNegative")) : NAME_None);
	}
	Output->SetText(FText::Format(NSLOCTEXT("PADO.NPC", "CraftBatchOutput", "제작 {0}회 · 결과 {1}개"), FText::AsNumber(CraftQuantity), FText::AsNumber(static_cast<int64>(Selected->CraftYield) * CraftQuantity)));
	Maximum->SetText(FText::Format(NSLOCTEXT("PADO.NPC", "CraftMaximumCount", "최대 {0}회 제작 가능"), FText::AsNumber(MaxCraft)));
	Quantity->SetText(FText::FromString(FString::FromInt(CraftQuantity)));
	Quantity->SetIsEnabled(!Screen().IsBusy() && MaxCraft > 0);
	Minus->SetIsEnabled(!Screen().IsBusy() && CraftQuantity > 1);
	Plus->SetIsEnabled(!Screen().IsBusy() && CraftQuantity < CraftMaximum);
	MaxButton->SetIsEnabled(!Screen().IsBusy() && CraftMaximum > 0);
	Confirm->SetIsEnabled(!Screen().IsBusy() && !Screen().IsServiceLocked() && bUnlocked && CraftMaximum >= CraftQuantity);
	if (Reason)
	{
		const TCHAR* ReasonKey = Screen().IsBusy() ? TEXT("Status.Pending") : Screen().IsServiceLocked() ? TEXT("Reject.ReadyLocked") : !bUnlocked ? TEXT("Reject.Locked") : CraftMaximum < CraftQuantity ? TEXT("Reject.NotEnoughItems") : nullptr;
		Reason->SetText(ReasonKey ? UPDServiceViewModel::Text(ReasonKey) : FText::GetEmpty());
		Reason->SetVisibility(ReasonKey ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (UWidget* Band = Find(TEXT("CraftActionReasonBand")))
			Band->SetVisibility(ReasonKey ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UPDNPCCraftPage::UpdateRecipeGridSize()
{
	if (!PageView || Screen().IsDialogShown()
		|| (Screen().GetActiveTab() != EPDServiceTab::Craft && Screen().GetActiveTab() != EPDServiceTab::CoreCraft)) return;
	auto* Grid = Cast<UWrapBox>(PageView->GetWidgetFromName(TEXT("CraftItemSlots")));
	const auto* Prototype = Cast<UUserWidget>(PageView->GetWidgetFromName(TEXT("CraftRecipePrototype")));
	const auto* Reference = Prototype ? Cast<USizeBox>(Prototype->GetWidgetFromName(TEXT("SizeBox_0"))) : nullptr;
	if (!Grid || !Reference || Grid->GetChildrenCount() == 0) return;
	const float Available = Grid->GetCachedGeometry().GetLocalSize().X;
	const float AuthoredWidth = Reference->GetWidthOverride();
	const float Gap = Grid->GetInnerSlotPadding().X;
	if (!FMath::IsFinite(Available) || Available <= 1.f || AuthoredWidth <= 1.f) return;
	const int32 Columns = FMath::Clamp(FMath::FloorToInt((Available + Gap) / (AuthoredWidth + Gap)), 2, 3);
	const float Width = FMath::Max(1.f, FMath::Min(AuthoredWidth, (Available - Gap * (Columns - 1)) / Columns));
	const float WrapWidth = Columns * Width + Gap * (Columns - 1);
	if (!Grid->UseExplicitWrapSize() || !FMath::IsNearlyEqual(Grid->GetWrapSize(), WrapWidth, .1f))
	{
		Grid->SetWrapSize(WrapWidth);
		Grid->SetExplicitWrapSize(true);
	}
	for (UWidget* Child : Grid->GetAllChildren())
		if (const auto* Card = Cast<UUserWidget>(Child))
			if (auto* Size = Cast<USizeBox>(Card->GetWidgetFromName(TEXT("SizeBox_0")));
				Size && !FMath::IsNearlyEqual(Size->GetWidthOverride(), Width, .1f))
			{
				Size->SetMinDesiredWidth(Width);
				Size->SetWidthOverride(Width);
			}
}

void UPDNPCCraftPage::ResetSelection()
{
	SelectedCraftItem = FGameplayTag();
	CraftQuantity = 1;
	CraftMaximum = 0;
}

void UPDNPCCraftPage::CaptureMenuBookmark(FPDNPCMenuBookmark& Bookmark) const
{
	Bookmark.OfferId = SelectedCraftItem.GetTagName();
	Bookmark.Quantity = CraftQuantity;
	if (const auto* Scroll = PageView ? Cast<UScrollBox>(PageView->GetWidgetFromName(TEXT("CraftListScroll"))) : nullptr)
		Bookmark.ScrollOffset = Scroll->GetScrollOffset();
}

void UPDNPCCraftPage::RestoreMenuBookmark(const FPDNPCMenuBookmark& Bookmark)
{
	// Refresh resolves removed recipes and clamps quantity against current materials
	// and unlocks; a bookmark never restores authority or an old material allowance.
	SelectedCraftItem = FGameplayTag::RequestGameplayTag(Bookmark.OfferId, false);
	CraftQuantity = FMath::Max(1, Bookmark.Quantity);
	Refresh();
	if (auto* Scroll = PageView ? Cast<UScrollBox>(PageView->GetWidgetFromName(TEXT("CraftListScroll"))) : nullptr)
		Scroll->SetScrollOffset(FMath::IsFinite(Bookmark.ScrollOffset) ? FMath::Max(0.f, Bookmark.ScrollOffset) : 0.f);
	NotifyPresentationChanged();
}

void UPDNPCCraftPage::HandleCraftQuantityCommitted(const FText& Text, ETextCommit::Type)
{
	int64 Value = 1;
	LexTryParseString(Value, *Text.ToString());
	CraftQuantity = static_cast<int32>(FMath::Clamp<int64>(Value, 1, FMath::Max(1, CraftMaximum)));
	Refresh(); NotifyPresentationChanged();
}
