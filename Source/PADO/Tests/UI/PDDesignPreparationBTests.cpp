// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Character/PDPlayerController.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "TextureResource.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Slate/WidgetRenderer.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDItemActionMenuWidget.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace PDDesignBTests
{
	struct FContext
	{
		UGameInstance* Instance;
		APDPlayerController* Controller;
		TArray<TStrongObjectPtr<UObject>> Keep;
		FContext()
		{
			ICommonInputModule::GetSettings().LoadData();
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->AddToRoot();
			Instance->InitializeStandalone();
			auto* Viewport = NewObject<UGameViewportClient>(GEngine);
			Instance->GetWorldContext()->GameViewport = Viewport;
			Viewport->Init(*Instance->GetWorldContext(), Instance, false);
			FString Error;
			auto* Local = Instance->CreateLocalPlayer(0, Error, false);
			check(Local);
			Controller = Instance->GetWorld()->SpawnActor<APDPlayerController>();
			Local->PlayerController = Controller;
			Controller->Player = Local;
			Controller->SetAsLocalPlayerController();
			bool Registered = false;
			for (auto It = Instance->GetWorld()->GetPlayerControllerIterator(); It; ++It) Registered |= It->Get() == Controller;
			if (!Registered) Instance->GetWorld()->AddController(Controller);
		}
		~FContext()
		{
			UWorld* World = Instance->GetWorld();
			Keep.Reset();
			Instance->Shutdown();
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			Instance->RemoveFromRoot();
		}
		UPDInventoryPresentation* Profile()
		{
			auto* P = DuplicateObject<UPDInventoryPresentation>(GetDefault<UPDInventoryUISettings>()->MainPresentation.LoadSynchronous(), Instance);
			Keep.Emplace(P);
			return P;
		}
	};
	int32 CountWidgets(UUserWidget& Widget)
	{
		int32 Count = 0;
		Widget.WidgetTree->ForEachWidget([&](UWidget*) { ++Count; });
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDesignBControlsTest, "PADO.UI.DesignPreparation.AuthoredControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDDesignBControlsTest::RunTest(const FString&)
{
	using namespace PDDesignBTests;
	FContext C;
	const auto* Settings = GetDefault<UPDInventoryUISettings>();
	for (const auto& Soft : {Settings->MainPresentation, Settings->TradePresentation})
	{
		auto* Profile = Soft.LoadSynchronous();
		auto* MenuClass = Profile->ActionMenuClass.LoadSynchronous();
		if (!TestNotNull(TEXT("Existing action menu WBP"), MenuClass)) return false;
		auto* Template = Cast<UWidgetBlueprintGeneratedClass>(MenuClass)->GetWidgetTreeArchetype();
		auto* Menu = CreateWidget<UPDItemActionMenuWidget>(C.Controller, MenuClass);
		Menu->InventoryPresentation = Profile;
		const auto Slate = Menu->TakeWidget();
		const int32 Before = CountWidgets(*Menu);
		auto* Drop = Cast<UButton>(Menu->GetWidgetFromName(TEXT("Button_Drop")));
		if (!TestNotNull(TEXT("Existing Drop style template"), Drop)) return false;
		const auto* DropText = PDInventoryUI::FindButtonLabel(Drop);
		const auto* AppearanceProperty = FindFProperty<FStructProperty>(MenuClass, TEXT("SharedAppearance"));
		if (!TestNotNull(TEXT("Item menu has shared appearance bindings"), AppearanceProperty)) return false;
		const auto& Appearance = *AppearanceProperty->ContainerPtrToValuePtr<FPDUIChromeBindings>(Menu);
		for (const TCHAR* Name : {TEXT("Button_Use"), TEXT("Button_Quickslot"), TEXT("Button_QuickslotRemove"),
			TEXT("Button_Quickslot3"), TEXT("Button_Quickslot4"), TEXT("Button_Quickslot5"), TEXT("Button_Quickslot6")})
		{
			const auto* AuthoredButton = Cast<UButton>(Template->FindWidget(Name));
			if (!TestNotNull(TEXT("Action exists in the saved WBP"), AuthoredButton)) return false;
			auto* Button = Cast<UButton>(Menu->GetWidgetFromName(Name));
			if (!TestNotNull(TEXT("Authored action initializes"), Button)) return false;
			const auto* Binding = Appearance.Widgets.FindByPredicate([Name](const FPDUIChromeBinding& Entry)
			{
				return Entry.WidgetName == FName(Name);
			});
			if (!TestNotNull(TEXT("Action assigns its shared color roles in the WBP"), Binding)) return false;
			FButtonStyle Expected = AuthoredButton->GetStyle();
			const auto ApplyExpectedColors = [Menu, Binding](FSlateBrush& Brush, EPDUIChromeColor FillRole)
			{
				const auto Fill = FPDUIChromeBindings::ResolveColor(FillRole, Brush.TintColor.GetSpecifiedColor(), Menu);
				const auto Outline = FPDUIChromeBindings::ResolveColor(Binding->Outline, Brush.OutlineSettings.Color.GetSpecifiedColor(), Menu);
				FPDUIChromeBindings::TintBrush(Brush, FillRole == EPDUIChromeColor::None ? nullptr : &Fill,
					Binding->Outline == EPDUIChromeColor::None ? nullptr : &Outline);
			};
			ApplyExpectedColors(Expected.Normal, Binding->Fill);
			ApplyExpectedColors(Expected.Hovered, Binding->HoveredFill);
			ApplyExpectedColors(Expected.Pressed, Binding->PressedFill);
			TestTrue(TEXT("Action applies its shared colors to its own WBP style"),
				FButtonStyle::StaticStruct()->CompareScriptStruct(&Button->GetStyle(), &Expected, 0));
			const auto* Label = PDInventoryUI::FindButtonLabel(Button);
			TestTrue(TEXT("Added labels keep the old per-screen Drop font/color"), Label && Label->GetFont() == DropText->GetFont()
				&& Label->GetColorAndOpacity() == DropText->GetColorAndOpacity());
		}
		const auto* Definition = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/Consumable/DA_Item_Heal.DA_Item_Heal"));
		if (!TestNotNull(TEXT("Real stackable item for shared action rules"), Definition)) return false;
		const FPDItemInstance Item = FPDItemInstance::MakeNew(Definition->ItemId, 5);
		Menu->Configure(nullptr, Item, 0, false, false, INDEX_NONE, FVector2D(100.f));
		TestTrue(TEXT("Split remains available for a stack"), Menu->GetWidgetFromName(TEXT("Button_Split"))->IsVisible());
		auto* Pick = Cast<UButton>(Menu->GetWidgetFromName(TEXT("Button_Quickslot")));
		Pick->OnClicked.Broadcast();
		TestTrue(TEXT("Existing quickslot action reveals the authored number row"), Menu->IsPickingQuickslot()
			&& Menu->GetWidgetFromName(TEXT("Panel_QuickslotNumbers"))->IsVisible());
		Menu->ConfigureForStash(nullptr, Item, 83, FVector2D(100.f));
		TestEqual(TEXT("Stash menus preserve actual source slot"), Menu->GetSlotIndex(), 83);
		TestFalse(TEXT("Stash menus hide the quickslot action"), Pick->IsVisible());
		TestFalse(TEXT("Stash menus clear number picking"), Menu->IsPickingQuickslot());
		TestEqual(TEXT("Repeated configuration never constructs extra widgets"), CountWidgets(*Menu), Before);
		TestNull(TEXT("Runtime-only Use fallback is gone"), Menu->GetWidgetFromName(TEXT("Button_UseRuntime")));
	}

	auto* P = Settings->MainPresentation.LoadSynchronous();
	auto* TileClass = P->ItemClass.LoadSynchronous();
	auto* Tile = CreateWidget<UPDInventoryItemWidget>(C.Controller, TileClass);
	const auto SlateTile = Tile->TakeWidget();
	auto* Key = Cast<UPDInputKeyWidget>(Tile->GetWidgetFromName(TEXT("Key_Quickslot")));
	if (!TestNotNull(TEXT("Key icon lives in the existing item WBP"), Key)) return false;
	TestNotNull(TEXT("Key icon is saved in the template"), Cast<UWidgetBlueprintGeneratedClass>(TileClass)->GetWidgetTreeArchetype()->FindWidget(TEXT("Key_Quickslot")));
	Key->IconHeight = 37.f;
	auto* KeySlot = Cast<UOverlaySlot>(Key->Slot);
	if (!TestNotNull(TEXT("Designer owns key placement"), KeySlot)) return false;
	const FMargin Padding(7.f, 9.f, 11.f, 13.f);
	KeySlot->SetPadding(Padding);
	const int32 Before = CountWidgets(*Tile);
	Tile->Setup(nullptr, FPDItemInstance(), 0, 80.f, false);
	Tile->SetQuickslot(0, false);
	TestEqual(TEXT("Key follows the current mapping"), Key->Key, PDInventoryUI::GetQuickslotKey(0, Tile));
	TestTrue(TEXT("Registered key is shown"), Key->IsVisible());
	Tile->SetQuickslot(INDEX_NONE, false);
	TestFalse(TEXT("Cleared quickslot hides the authored key"), Key->IsVisible());
	Tile->SetQuickslot(2, true);
	TestEqual(TEXT("Runtime data does not overwrite designer key height"), Key->IconHeight, 37.f);
	TestTrue(TEXT("Runtime data does not overwrite designer key padding"), KeySlot->GetPadding() == Padding);
	TestEqual(TEXT("No extra key or unused number text is constructed"), CountWidgets(*Tile), Before);
	TestNull(TEXT("Legacy hidden runtime number text is gone"), Tile->GetWidgetFromName(TEXT("Text_QuickslotRuntime")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDesignBPaletteTest, "PADO.UI.DesignPreparation.ItemPaletteOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDDesignBPaletteTest::RunTest(const FString&)
{
	using namespace PDDesignBTests;
	FContext C;
	auto* P = C.Profile();
	P->bUsePresentationPalette = true;
	P->ItemPalette.Default = FLinearColor(.3f, .6f, .2f, 1.f);
	P->ItemPalette.Ammo = FLinearColor(.7f, .2f, .1f, 1.f);
	P->ItemPalette.Unrevealed = FLinearColor(.02f, .03f, .04f, 1.f);
	P->ItemPalette.RevealHighlight = FLinearColor(.8f, .1f, .6f, 1.f);
	P->RevealHighlightBlend = 1.f;
	P->bShowItemOutlineStates = true;
	// Exercise the opt-in type palette independently of the current screen's chosen style.
	P->bUseItemTypeBackground = true;
	P->ItemStateOutlineWidth = 6.f;
	auto* Tile = CreateWidget<UPDInventoryItemWidget>(C.Controller, P->ItemClass.LoadSynchronous());
	Tile->InventoryPresentation = P;
	auto* Border = Cast<UBorder>(Tile->GetWidgetFromName(TEXT("Border_Background")));
	if (!TestNotNull(TEXT("Existing item background"), Border)) return false;
	Tile->Setup(nullptr, FPDItemInstance(), 0, 80.f, false);
	const auto Slate = Tile->TakeWidget();
	TestTrue(TEXT("Presentation palette supplies item color"), Border->GetBrushColor() == P->ItemPalette.Default);
	Tile->SetSelected(true);
	TestEqual(TEXT("Selection outline width is editable in the presentation"), Border->Background.OutlineSettings.Width, 6.f);
	Tile->SetSelected(false);
	TestTrue(TEXT("Selection reset restores the configured base tint"), Border->GetBrushColor() == P->ItemPalette.Default);
	Tile->SetContainerState(true, false, false);
	TestTrue(TEXT("Unrevealed items use the same presentation palette"), Border->GetBrushColor() == P->ItemPalette.Unrevealed);
	Tile->Setup(nullptr, FPDItemInstance(), 0, 80.f, false);
	Tile->SetContainerState(false, false, true);
	TestTrue(TEXT("Reveal highlight tint/blend is configurable"), Border->GetBrushColor().Equals(P->ItemPalette.RevealHighlight));
	P->bUsePresentationPalette = false;
	Tile->Setup(nullptr, FPDItemInstance(), 0, 80.f, false);
	TestTrue(TEXT("Legacy presentations keep their project color fallback"), Border->GetBrushColor() == GetDefault<UPDInventoryUISettings>()->DefaultItemColor);
	P->bUsePresentationPalette = true;
	P->bUseItemTypeBackground = false;
	auto* Authored = CreateWidget<UPDInventoryItemWidget>(C.Controller, P->ItemClass.LoadSynchronous());
	Authored->InventoryPresentation = P;
	auto* AuthoredBorder = Cast<UBorder>(Authored->GetWidgetFromName(TEXT("Border_Background")));
	const FLinearColor Base(.45f, .15f, .55f, .7f);
	AuthoredBorder->SetBrushColor(Base);
	Authored->Setup(nullptr, FPDItemInstance(), 0, 80.f, false);
	const auto AuthoredSlate = Authored->TakeWidget();
	Authored->SetSelected(true);
	Authored->SetSelected(false);
	TestTrue(TEXT("Opting out of type tint preserves the authored WBP base color"), AuthoredBorder->GetBrushColor() == Base);
	P->bTintTooltipNameByItemType = true;
	P->TooltipNameTintBoost = 1.f;
	auto* Tooltip = CreateWidget<UPDItemTooltipWidget>(C.Controller, P->TooltipClass.LoadSynchronous());
	Tooltip->InventoryPresentation = P;
	Tooltip->Configure(FPDItemInstance());
	auto* Name = Cast<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("Text_Name")));
	TestTrue(TEXT("Tooltip type color uses the same palette and editable boost"), Name && Name->GetColorAndOpacity().GetSpecifiedColor() == P->ItemPalette.Default);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDesignBAppearancePriorityTest, "PADO.UI.DesignPreparation.AppearancePriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDDesignBAppearancePriorityTest::RunTest(const FString&)
{
	using namespace PDDesignBTests;
	FContext C;
	auto* P = C.Profile();
	auto* Menu = CreateWidget<UPDItemActionMenuWidget>(C.Controller, P->ActionMenuClass.LoadSynchronous());
	Menu->InventoryPresentation = P;
	auto* Drop = Cast<UButton>(Menu->GetWidgetFromName(TEXT("Button_Drop")));
	auto* Label = PDInventoryUI::FindButtonLabel(Drop);
	if (!TestNotNull(TEXT("Menu label"), Label)) return false;
	FPDInventoryWidgetAppearance Value;
	Value.WidgetName = Label->GetFName();
	Value.bOverrideFont = Value.bOverrideTextColor = true;
	Value.Font = Label->GetFont();
	Value.Font.Size = 31.f;
	Value.TextColor = FSlateColor(FLinearColor(.7f, .15f, .8f, 1.f));
	FPDInventoryPartAppearance Part;
	Part.WidgetClass = UPDItemActionMenuWidget::StaticClass();
	Part.Widgets.Add(Value);
	P->Appearance = {Part};
	const auto Slate = Menu->TakeWidget();
	TestEqual(TEXT("Explicit screen font is applied to the menu"), Label->GetFont().Size, 31.f);
	TestTrue(TEXT("Explicit screen color is applied to the menu"), Label->GetColorAndOpacity() == Value.TextColor);
	Menu->ConfigureForStash(nullptr, FPDItemInstance(), 83, FVector2D(50.f));
	TestEqual(TEXT("Data configuration keeps the explicit font"), Label->GetFont().Size, 31.f);
	for (const bool PreserveLayout : {true, false})
	{
		P->bPreserveAuthoredLayout = PreserveLayout;
		FPDInventoryWidgetAppearance SlotValue;
		SlotValue.WidgetName = TEXT("Border_Slot");
		SlotValue.bOverrideBrushColor = true;
		SlotValue.BrushColor = FLinearColor(.3f, .7f, .2f, .8f);
		FPDInventoryPartAppearance SlotPart;
		SlotPart.WidgetClass = UPDEquipmentSlotWidget::StaticClass();
		SlotPart.Widgets.Add(SlotValue);
		P->Appearance = {SlotPart};
		auto* SlotClass = LoadClass<UPDEquipmentSlotWidget>(nullptr, TEXT("/Game/PADO/UI/Inventory/WBP_EquipmentSlot.WBP_EquipmentSlot_C"));
		if (!TestNotNull(TEXT("Existing equipment slot WBP"), SlotClass)) return false;
		auto* Slot = CreateWidget<UPDEquipmentSlotWidget>(Menu, SlotClass);
		const auto SlotSlate = Slot->TakeWidget();
		Slot->SetItem(nullptr, false);
		auto* Border = Cast<UBorder>(Slot->GetWidgetFromName(TEXT("Border_Slot")));
		TestTrue(TEXT("Equipment reset keeps explicit base color with either layout"), Border && Border->GetBrushColor() == SlotValue.BrushColor);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDDesignBKeyThemeTest, "PADO.UI.DesignPreparation.InputKeyTheme",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDDesignBKeyThemeTest::RunTest(const FString&)
{
	using namespace PDDesignBTests;
	FContext C;
	auto* Theme = NewObject<UPDUITheme>(C.Instance);
	C.Keep.Emplace(Theme);
	Theme->InputKeyFontScale = .3f;
	const auto Narrow = PDInputKey::Measure(FText::FromString(TEXT("WWWW")), 48.f, Theme);
	Theme->InputKeyFontScale = .8f;
	TestTrue(TEXT("Theme font scale affects measured key width"), PDInputKey::Measure(FText::FromString(TEXT("WWWW")), 48.f, Theme).X > Narrow.X);
	Theme->InputKeyFace = FLinearColor(.04f, .8f, .12f, 1.f);
	Theme->InputKeyInk = FLinearColor(.9f, .01f, .01f, 1.f);
	Theme->InputKeyShadow = FLinearColor(.01f, .02f, .9f, 1.f);
	if (!FApp::CanEverRender()) { AddWarning(TEXT("Input key pixel verification requires RHI")); return true; }
	auto* Key = NewObject<UPDInputKeyWidget>(C.Instance);
	C.Keep.Emplace(Key);
	Key->ThemeOverride = Theme;
	Key->Key = EKeys::SpaceBar;
	Key->IconHeight = 48.f;
	FWidgetRenderer Renderer(false, false);
	auto* Target = Renderer.DrawWidget(Key->TakeWidget(), FVector2D(96.f, 48.f));
	if (!TestNotNull(TEXT("Authored key renders with its explicit theme"), Target)) return false;
	TArray<FColor> Pixels;
	if (!TestTrue(TEXT("Key pixels read back"), Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels))) return false;
	if (!TestEqual(TEXT("Expected render target size"), Pixels.Num(), 96 * 48)) return false;
	const auto Face = Pixels[10 * 96 + 5];
	const auto Ink = Pixels[20 * 96 + 40];
	const auto Shadow = Pixels[46 * 96 + 48];
	TestTrue(TEXT("Key face color comes from the theme asset"), Face.G > Face.R * 3 && Face.G > Face.B * 2);
	TestTrue(TEXT("Key symbol color comes from the theme asset"), Ink.R > Ink.G * 3 && Ink.R > Ink.B * 3);
	TestTrue(TEXT("Key depth color comes from the theme asset"), Shadow.B > Shadow.R * 3 && Shadow.B > Shadow.G * 3);
	return true;
}

#endif
