// Copyright PADO. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Struct/PDItemInstance.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemActionMenuWidget.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UI/NPC/Quest/PDNPCQuestWidget.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/NPC/Widget/PDTradeInventoryPanel.h"

namespace PDInventoryControlsTests { bool Capture(const TSharedRef<SWidget>& Slate,const TCHAR* Name,FVector2D Size); }
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPDDesignEViewsTest, "PADO.UI.DesignPreparationE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FPDDesignEViewsTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const TCHAR* Name : {TEXT("ActualLayouts"), TEXT("LegacyBindings"), TEXT("ItemContentAndMenu")})
	{
		Names.Add(Name); Commands.Add(Name);
	}
}

bool FPDDesignEViewsTest::RunTest(const FString& Case)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot(); Instance->InitializeStandalone();
	ON_SCOPE_EXIT
	{
		UWorld* World = Instance->GetWorld();
		Instance->Shutdown(); GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false); Instance->RemoveFromRoot();
	};
	if (Case == TEXT("ActualLayouts"))
	{
		auto* Shell = CreateWidget<UPDNPCTradeWidget>(Instance);
		auto* Panel = CreateWidget<UPDTradeInventoryPanel>(Instance);
		auto* Prompt = CreateWidget<UPDInteractionPromptWidget>(Instance);
		const auto ShellSlate = Shell->TakeWidget();
		const auto PanelSlate = Panel->TakeWidget();
		const auto PromptSlate = Prompt->TakeWidget();
		for (UUserWidget* Owner : {static_cast<UUserWidget*>(Shell), static_cast<UUserWidget*>(Panel), static_cast<UUserWidget*>(Prompt)})
		{
			auto* Layout = Cast<UUserWidget>(Owner->GetRootWidget());
			if (!TestNotNull(TEXT("Visible root is the original WBP instance"), Layout)) return false;
			TestTrue(TEXT("Authored controls remain owned by that instance"), Layout->WidgetTree->GetOuter() == Layout);
			TestTrue(TEXT("A rebuild lookup resolves the same instance"), PDNPCDesigner::GetLayout(Owner) == Layout);
			TestTrue(TEXT("The layout keeps its player context"), Layout->GetOwningLocalPlayer() == Owner->GetOwningLocalPlayer());
		}
		auto* ShellView = PDNPCDesigner::GetLayout(Shell);
		TestEqual(TEXT("Shell reuses its configured WBP"), ShellView->GetClass(), Shell->ShellViewClass.Get());
		auto* Tab = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(Shell, TEXT("Tab_Trade")));
		if (!TestNotNull(TEXT("Named binding resolves the visible WBP button"), Tab)) return false;
		TestTrue(TEXT("Named control and WBP event target are identical"), Tab == ShellView->GetWidgetFromName(TEXT("Tab_Trade")));
		auto* Slot = Cast<UHorizontalBoxSlot>(Tab->Slot);
		if (!TestNotNull(TEXT("Authored service tab slot"), Slot)) return false;
		Slot->SetPadding(FMargin(13, 7, 17, 9));
		int32 DesignerClicks = 0;
		Tab->OnClicked().AddLambda([&] { ++DesignerClicks; });
		Shell->SetServiceTabs({EPDServiceTab::Quest});
		Shell->SetServiceTabs({EPDServiceTab::Quest, EPDServiceTab::Trade});
		TestTrue(TEXT("Reattaching a role tab keeps its live authored slot"), Cast<UHorizontalBoxSlot>(Tab->Slot)->GetPadding() == FMargin(13, 7, 17, 9));
		Tab->OnClicked().Broadcast();
		TestEqual(TEXT("The designer listener survives role changes"), DesignerClicks, 1);
		TestTrue(TEXT("Native behavior is bound to the same clicked instance"), Shell->GetActiveTab() == EPDServiceTab::Trade);
	}
	else if (Case == TEXT("LegacyBindings"))
	{
		auto* Quest = CreateWidget<UPDNPCQuestWidget>(Instance);
		const auto Slate = Quest->TakeWidget();
		auto* Layout = PDNPCDesigner::GetLayout(Quest);
		TestEqual(TEXT("Conditional legacy path reuses its existing layout"), Layout->GetClass(), Quest->LayoutClass.Get());
		auto* Action = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(Quest, TEXT("LegacyAction")));
		if (!TestNotNull(TEXT("Legacy action"), Action)) return false;
		int32 DesignerClicks = 0, NativeRequests = 0;
		Action->OnClicked().AddLambda([&] { ++DesignerClicks; });
		Quest->ReleaseSlateResources(true);
		const auto Rebuilt = Quest->TakeWidget();
		TestTrue(TEXT("Rebuilding keeps the actual WBP and its control identity"), Layout == PDNPCDesigner::GetLayout(Quest) && Action == PDNPCDesigner::FindWidget(Quest, TEXT("LegacyAction")));
		auto* VM = NewObject<UPDQuestViewModel>(Quest);
		Quest->ViewModel = VM;
		FPDQuestSnapshot Snapshot;
		Snapshot.Definition.QuestId = TEXT("Test.Quest");
		Snapshot.Definition.RequiredItemId = TEXT("Test.Material"); Snapshot.Definition.RequiredQuantity = 1;
		Snapshot.Definition.RewardItemId = TEXT("Test.Reward"); Snapshot.Definition.RewardQuantity = 1;
		VM->OnNativeRequest.AddLambda([&](const FPDQuestRequest& Request)
		{
			++NativeRequests;
			VM->CompleteRequest(Request.RequestId, false, FText::GetEmpty(), Snapshot);
		});
		TestTrue(TEXT("Existing legacy VM accepts the fixture"), VM->SetSnapshot(Snapshot));
		Quest->RefreshPresentation();
		Action->OnClicked().Broadcast();
		TestEqual(TEXT("Rebuild preserves the designer click listener"), DesignerClicks, 1);
		TestEqual(TEXT("Native action is neither skipped nor duplicated"), NativeRequests, 1);
		// A custom WBP can author controls directly on the native host instead of using LayoutClass.
		// Its Blueprint listener is bound to the same object as the native action.
		auto* Direct = CreateWidget<UPDNPCQuestWidget>(Instance);
		auto* Body = Direct->WidgetTree->ConstructWidget<UVerticalBox>();
		Direct->WidgetTree->RootWidget = Body;
		auto* ButtonClass = LoadClass<UPDButtonBase>(nullptr, TEXT("/Game/PADO/UI/Common/WBP_PDButton.WBP_PDButton_C"));
		auto* DirectAction = CreateWidget<UPDButtonBase>(Direct, ButtonClass, TEXT("LegacyAction"));
		Body->AddChildToVerticalBox(DirectAction);
		int32 DirectDesignerClicks = 0;
		DirectAction->OnClicked().AddWeakLambda(Direct, [&] { ++DirectDesignerClicks; });
		const auto DirectSlate = Direct->TakeWidget();
		TestTrue(TEXT("A directly authored host keeps its own tree"), PDNPCDesigner::GetLayout(Direct) == Direct);
		Direct->ViewModel = VM;
		Direct->RefreshPresentation();
		DirectAction->OnClicked().Broadcast();
		TestEqual(TEXT("Same-owner designer listener remains bound"), DirectDesignerClicks, 1);
		TestEqual(TEXT("Same-owner designer binding does not suppress the native action"), NativeRequests, 2);
		Direct->ViewModel = nullptr;
		Quest->ViewModel = nullptr;
		VM->DeinitializeViewModel();
	}
	else
	{
		const auto* Base = GetDefault<UPDInventoryUISettings>()->MainPresentation.LoadSynchronous();
		auto* Presentation = DuplicateObject<UPDInventoryPresentation>(Base, Instance);
		auto* Tooltip = CreateWidget<UPDItemTooltipWidget>(Instance, Presentation->TooltipClass.LoadSynchronous());
		auto* Menu = CreateWidget<UPDItemActionMenuWidget>(Instance, Presentation->ActionMenuClass.LoadSynchronous());
		Tooltip->InventoryPresentation = Presentation;
		const auto TooltipSlate = Tooltip->TakeWidget(); const auto MenuSlate = Menu->TakeWidget();
		auto* Name = Cast<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("Text_Name")));
		auto* Description = Cast<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("Text_Desc")));
		const FSlateFontInfo Font = Name->GetFont(); const FSlateColor Color = Name->GetColorAndOpacity();
		auto* Weapon = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle.DA_Item_AssaultRifle"));
		auto* Heal = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Heal.DA_Item_Heal"));
		if (!TestNotNull(TEXT("Actual weapon"), Weapon) || !TestNotNull(TEXT("Actual consumable"), Heal)) return false;
		const FPDItemInstance WeaponItem = FPDItemInstance::MakeNew(Weapon->ItemId, 1);
		const FPDItemInstance HealItem = FPDItemInstance::MakeNew(Heal->ItemId, 3);
		TestTrue(TEXT("Shared content builder resolves actual catalog definitions"), PDInventoryUI::FindDefinition(Instance, WeaponItem) == Weapon);
		Tooltip->Configure(WeaponItem);
		TestTrue(TEXT("Weapon tooltip shows its prepared magazine content"), Description->IsVisible() && !Description->GetText().IsEmpty());
		Presentation->bTintTooltipNameByItemType = true;
		Tooltip->Configure(WeaponItem);
		Presentation->bTintTooltipNameByItemType = false;
		Tooltip->Configure(HealItem, 0);
		TestEqual(TEXT("Healing reuse replaces the old weapon description"), Description->GetText().ToString(), PDInventoryUI::GetText(TEXT("Tooltip.HealingDescription")).ToString());
		TestTrue(TEXT("Disabling item tint restores the authored name color"), Name->GetColorAndOpacity() == Color);
		TestTrue(TEXT("Content refresh preserves the authored font"), Name->GetFont() == Font);
		TestEqual(TEXT("Tooltip name is prepared from item data"), Name->GetText().ToString(), Heal->DisplayName.ToString());
		for (const TCHAR* Key : {TEXT("Tooltip.Stat.BodyArmorGrade"), TEXT("Tooltip.Stat.HeadArmorGrade")})
		{
			FName Table; FString Entry;
			TestTrue(TEXT("Armor stat labels preserve existing table localization"), FTextInspector::GetTableIdAndKey(PDInventoryUI::GetText(Key), Table, Entry));
			TestFalse(TEXT("Armor stat labels resolve to real text"), PDInventoryUI::GetText(Key).ToString().Contains(TEXT("MISSING")));
		}
		const auto Button = [Menu](const TCHAR* WidgetName) { return Cast<UButton>(Menu->GetWidgetFromName(WidgetName)); };
		Menu->Configure(nullptr, HealItem, 0, false, false, 0, FVector2D::ZeroVector);
		TestTrue(TEXT("Consumable uses the existing use/quickslot controls"), Button(TEXT("Button_Use"))->IsVisible() && Button(TEXT("Button_QuickslotRemove"))->IsVisible());
		Menu->ConfigureForStash(nullptr, HealItem, 83, FVector2D::ZeroVector);
		TestTrue(TEXT("Stash exposes split and discard without carried-item use actions"), Button(TEXT("Button_Split"))->IsVisible() && Button(TEXT("Button_Drop"))->IsVisible() && !Button(TEXT("Button_Use"))->IsVisible());
		auto LoadedWeapon=WeaponItem;LoadedWeapon.LoadedAmmo=7;
		LoadedWeapon.LoadedAmmoItemId = Weapon->FindTrait<UPDItemMagazineTrait>()->StartingAmmoItemId;
		Menu->Configure(nullptr,LoadedWeapon,1,false,false,INDEX_NONE,FVector2D::ZeroVector);
		TestTrue(TEXT("Loaded bag weapon exposes unloading"),Button(TEXT("Button_UnloadAmmo")) && Button(TEXT("Button_UnloadAmmo"))->IsVisible());
		PDInventoryControlsTests::Capture(MenuSlate,TEXT("LoadedWeapon-UnloadMenu.png"),FVector2D(800,600));
		Menu->ConfigureForStash(nullptr,LoadedWeapon,1,FVector2D::ZeroVector);
		TestTrue(TEXT("Loaded stash weapon exposes unloading"),Button(TEXT("Button_UnloadAmmo"))->IsVisible());
		Menu->Configure(nullptr,WeaponItem,1,false,false,INDEX_NONE,FVector2D::ZeroVector);
		TestFalse(TEXT("Empty weapon hides unloading on menu reuse"),Button(TEXT("Button_UnloadAmmo"))->IsVisible());
		Menu->Configure(nullptr, WeaponItem, 1, true, false, INDEX_NONE, FVector2D::ZeroVector);
		TestTrue(TEXT("Equipment reuse restores hold/equip/drop and clears consumable actions"), Button(TEXT("Button_Hold"))->IsVisible() && Button(TEXT("Button_Equip"))->IsVisible() && Button(TEXT("Button_Drop"))->IsVisible() && !Button(TEXT("Button_Use"))->IsVisible());
	}
	return true;
}
#endif
