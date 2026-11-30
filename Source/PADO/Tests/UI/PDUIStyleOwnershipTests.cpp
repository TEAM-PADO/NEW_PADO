// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Inventory/PDItemContainer.h"
#include "ICommonInputModule.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUserWidget.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UObject/UnrealType.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventorySectionWidget.h"
#include "UI/Inventory/PDInventoryCellWidget.h"
#include "UI/Inventory/PDItemActionMenuWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryPartWidget.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UObject/UnrealType.h"

namespace PDUIStyleTests
{
	struct FContext
	{
		UGameInstance* Instance;
		FContext()
		{
			ICommonInputModule::GetSettings().LoadData();
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->AddToRoot();
			Instance->InitializeStandalone();
		}
		~FContext()
		{
			UWorld* World = Instance->GetWorld();
			Instance->Shutdown();
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			Instance->RemoveFromRoot();
		}
	};

	UClass* Load(const TCHAR* Path)
	{
		return LoadClass<UUserWidget>(nullptr, *FString::Printf(TEXT("%s.%s_C"), Path, *FPackageName::GetShortName(Path)));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIDesignerStyleTest, "PADO.UI.StyleOwnership.DesignerDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDUIDesignerStyleTest::RunTest(const FString&)
{
	PDUIStyleTests::FContext Context;
	const TCHAR* Paths[] = {
		TEXT("/Game/PADO/UI/Common/WBP_PDButton"),
		TEXT("/Game/PADO/UI/Settings/WBP_SettingsButton"),
		TEXT("/Game/PADO/UI/Settings/WBP_SettingRowFrame"),
		TEXT("/Game/PADO/UI/Inventory/WBP_InventorySection"),
		TEXT("/Game/PADO/UI/Inventory/WBP_InventoryCell"),
		TEXT("/Game/PADO/UI/Inventory/WBP_ItemActionMenu"),
		TEXT("/Game/PADO/UI/Inventory/WBP_ItemTooltip")
	};
	for (const TCHAR* Path : Paths)
	{
		UClass* Class = PDUIStyleTests::Load(Path);
		if (!TestNotNull(Path, Class)) continue;
		const auto* GeneratedClass = Cast<UWidgetBlueprintGeneratedClass>(Class);
		if (!TestNotNull(TEXT("WBP generated class"), GeneratedClass)) continue;
		UUserWidget* Widget = CreateWidget<UUserWidget>(Context.Instance, Class);
		if (!TestNotNull(TEXT("WBP instance"), Widget)) continue;
		Widget->TakeWidget();
		const FPDUIChromeBindings* SharedAppearance = nullptr;
		if (const auto* Part = Cast<UPDUserWidget>(Widget))
			SharedAppearance = &Part->GetChromeAppearance();
		if (Cast<UPDInventoryPartWidget>(Widget))
		{
			const auto* Scope = FindFProperty<FBoolProperty>(Class, TEXT("bLimitSharedAppearanceToInventoryPresentation"));
			const auto* Bindings = FindFProperty<FStructProperty>(Class, TEXT("SharedAppearance"));
			if (Scope && Bindings && (!Scope->GetPropertyValue_InContainer(Widget) || PDInventoryUI::GetPresentation(Widget).bUseSharedAppearance))
				SharedAppearance = Bindings->ContainerPtrToValuePtr<FPDUIChromeBindings>(Widget);
		}
		int32 ComparedTexts = 0;
		GeneratedClass->GetWidgetTreeArchetype()->ForEachWidget([&](UWidget* Template)
		{
			const auto* Expected = Cast<UTextBlock>(Template);
			const auto* Actual = Cast<UTextBlock>(Widget->GetWidgetFromName(Template->GetFName()));
			if (!Expected) return;
			if (!TestNotNull(TEXT("Authored text remains in the runtime tree"), Actual)) return;
			++ComparedTexts;
			const FString Label = FString::Printf(TEXT("%s / %s"), Path, *Template->GetName());
			FSlateFontInfo ExpectedFont=Expected->GetFont();FSlateColor ExpectedColor=Expected->GetColorAndOpacity();
			// Explicit presentation/style assets are authored design owners too.
			if(Cast<UPDInventoryPartWidget>(Widget))
				for(const auto& Part:PDInventoryUI::GetPresentation(Widget).Appearance)
					if(Part.WidgetClass && Widget->IsA(Part.WidgetClass))for(const auto& Value:Part.Widgets)
						if(Value.WidgetName==Template->GetFName()){if(Value.bOverrideFont)ExpectedFont=Value.Font;if(Value.bOverrideTextColor)ExpectedColor=Value.TextColor;}
			if (SharedAppearance)
			{
				const auto* Binding = SharedAppearance->Widgets.FindByPredicate([Template](const FPDUIChromeBinding& Value)
				{
					return Value.WidgetName == Template->GetFName() && Value.Text != EPDUIChromeColor::None;
				});
				if (Binding)
					ExpectedColor = FSlateColor(FPDUIChromeBindings::ResolveColor(Binding->Text, ExpectedColor.GetSpecifiedColor(), Widget)
						.CopyWithNewOpacity(ExpectedColor.GetSpecifiedColor().A));
			}
			if(const auto* Button=Cast<UPDButtonBase>(Widget);Button && Button->bUseStyleTextColor && Template->GetFName()==TEXT("Text_Label"))
				if(const auto* Style=Button->GetStyle())if(const auto* TextStyle=Style->NormalTextStyle.GetDefaultObject())ExpectedColor=FSlateColor(TextStyle->Color);
			TestTrue(Label + TEXT(" keeps authored font"), Actual->GetFont() == ExpectedFont);
			TestTrue(Label + TEXT(" keeps authored color"), Actual->GetColorAndOpacity() == ExpectedColor);
		});
		if (!FString(Path).EndsWith(TEXT("WBP_InventoryCell")))
			TestTrue(TEXT("At least one authored text was compared"), ComparedTexts > 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIThemeBoundaryTest, "PADO.UI.StyleOwnership.ThemeBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDUIThemeBoundaryTest::RunTest(const FString&)
{
	PDUIStyleTests::FContext Context;
	UClass* Class = PDUIStyleTests::Load(TEXT("/Game/PADO/UI/Settings/WBP_SettingRowFrame"));
	if (!TestNotNull(TEXT("Settings frame WBP"), Class)) return false;
	auto* Owner = CreateWidget<UUserWidget>(Context.Instance, Class);
	auto* Foreign = CreateWidget<UUserWidget>(Context.Instance, Class);
	UWidgetTree* Tree = Owner->WidgetTree;
	auto* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_Window"));
	Size->SetWidthOverride(713.f); Size->SetHeightOverride(419.f);
	Tree->RootWidget = Size;
	auto* Border = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_Window"));
	const FMargin Padding(3.f, 5.f, 7.f, 9.f);
	Border->SetPadding(Padding); Size->SetContent(Border);
	auto* Column = Tree->ConstructWidget<UVerticalBox>(); Border->SetContent(Column);
	auto* Text = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("OwnedInk")); Column->AddChild(Text);
	auto* ForeignText = Foreign->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ForeignInk")); Column->AddChild(ForeignText);
	const FSlateFontInfo AuthoredFont = Text->GetFont();
	const FSlateFontInfo ForeignFont = ForeignText->GetFont();
	const FSlateColor ForeignColor = ForeignText->GetColorAndOpacity();
	auto* Theme = NewObject<UPDUITheme>();
	const FLinearColor Ink(.13f, .27f, .39f);
	Theme->ChromeColors.Add(EPDUIChromeColor::SecondaryText, Ink);
	const auto* ThemeOverrideProperty = FindFProperty<FSoftObjectProperty>(Class, TEXT("ThemeOverride"));
	if (!TestNotNull(TEXT("Settings frame theme override"), ThemeOverrideProperty)) return false;
	*ThemeOverrideProperty->ContainerPtrToValuePtr<TSoftObjectPtr<UPDUITheme>>(Owner) = Theme;
	FPDUIChromeBindings Bindings;
	auto& OwnedBinding = Bindings.Widgets.AddDefaulted_GetRef();
	OwnedBinding.WidgetName = TEXT("OwnedInk");
	OwnedBinding.Text = EPDUIChromeColor::SecondaryText;
	auto& ForeignBinding = Bindings.Widgets.AddDefaulted_GetRef();
	ForeignBinding.WidgetName = TEXT("ForeignInk");
	ForeignBinding.Text = EPDUIChromeColor::SecondaryText;
	Bindings.Apply(*Owner);
	TestTrue(TEXT("Explicit theme preserves the authored font"), Text->GetFont() == AuthoredFont);
	TestTrue(TEXT("Explicit theme applies owned color"), Text->GetColorAndOpacity() == FSlateColor(Ink));
	TestEqual(TEXT("Theme keeps authored width"), Size->GetWidthOverride(), 713.f);
	TestEqual(TEXT("Theme keeps authored height"), Size->GetHeightOverride(), 419.f);
	TestTrue(TEXT("Theme keeps authored padding"), Border->GetPadding() == Padding);
	TestTrue(TEXT("Theme does not cross a foreign WidgetTree"), ForeignText->GetFont() == ForeignFont && ForeignText->GetColorAndOpacity() == ForeignColor);

	auto* Frame = CreateWidget<UPDUserWidget>(Context.Instance, Class);
	Theme->ChromeColors.Add(EPDUIChromeColor::RecessedPanel, Ink);
	*ThemeOverrideProperty->ContainerPtrToValuePtr<TSoftObjectPtr<UPDUITheme>>(Frame) = Theme;
	const auto* FrameBorder = Cast<UBorder>(Frame->GetWidgetFromName(TEXT("Border_Row")));
	if (!TestNotNull(TEXT("Settings frame border"), FrameBorder)) return false;
	const float FrameAlpha = FrameBorder->Background.TintColor.GetSpecifiedColor().A;
	Frame->TakeWidget();
	TestEqual(TEXT("The frame reads the WBP theme override and preserves the brush alpha"),
		FrameBorder->Background.TintColor.GetSpecifiedColor(), Ink.CopyWithNewOpacity(FrameAlpha));
	TestEqual(TEXT("An unspecified override role still inherits the project color"),
		FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::Text, FLinearColor::Transparent, Frame),
		FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::Text, FLinearColor::Transparent));
	return true;
}

struct FPDButtonFocusAccess : UPDButtonBase
{
	using UPDButtonBase::NativeOnAddedToFocusPath;
	using UPDButtonBase::NativeOnRemovedFromFocusPath;
	using UPDButtonBase::NativeOnUnhovered;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIButtonStylePriorityTest, "PADO.UI.StyleOwnership.ButtonPriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDUIButtonStylePriorityTest::RunTest(const FString&)
{
	PDUIStyleTests::FContext Context;
	UClass* Class = PDUIStyleTests::Load(TEXT("/Game/PADO/UI/Settings/WBP_SettingsButton"));
	auto* Override = LoadClass<UCommonButtonStyle>(nullptr, TEXT("/Game/PADO/UI/NPC/BP_NPCPrimaryButtonStyle.BP_NPCPrimaryButtonStyle_C"));
	if (!TestNotNull(TEXT("Button WBP"), Class) || !TestNotNull(TEXT("Override style"), Override)) return false;
	auto* Button = CreateWidget<UPDButtonBase>(Context.Instance, Class);
	UCommonButtonStyle* Authored = Button->GetStyle();
	if (!TestNotNull(TEXT("Authored button style"), Authored)) return false;
	Button->TakeWidget();
	TestTrue(TEXT("Authored Style wins over shared theme"), Button->GetStyle() == Authored);
	Button->SetPresentationStyle(Override);
	TestTrue(TEXT("Explicit presentation override wins"), Button->GetStyle()->GetClass() == Override);
	Button->ReleaseSlateResources(true); Button->TakeWidget();
	TestTrue(TEXT("Explicit override survives reconstruction"), Button->GetStyle()->GetClass() == Override);
	Button->SetPresentationStyle(nullptr);
	TestTrue(TEXT("Clearing override restores the authored Style"), Button->GetStyle() == Authored);
	Button->bPreferLocalStyle = true;
	Button->SetPresentationStyle(Override);
	TestTrue(TEXT("An individual WBP can retain its Designer Style"), Button->GetStyle() == Authored);
	Button->bPreferLocalStyle = false;
	Button->SetPresentationStyle(nullptr);

	auto* Theme = const_cast<UPDUITheme*>(UPDUITheme::Get());
	const TSubclassOf<UCommonButtonStyle> OriginalStyle = Authored->GetClass();
	auto* RegisteredStyle = Theme->ButtonStyleOverrides.Find(OriginalStyle);
	if (TestNotNull(TEXT("Legacy authored style is registered in the project theme"), RegisteredStyle))
	{
		const TGuardValue<TSubclassOf<UCommonButtonStyle>> TemporarySharedStyle(*RegisteredStyle, Override);
		auto* SharedButton = CreateWidget<UPDButtonBase>(Context.Instance, Class);
		SharedButton->TakeWidget();
		TestTrue(TEXT("Changing the registered preset updates a newly constructed button"),
			SharedButton->GetStyle() && SharedButton->GetStyle()->GetClass() == Override);
		auto* LocalButton = CreateWidget<UPDButtonBase>(Context.Instance, Class);
		LocalButton->bPreferLocalStyle = true;
		LocalButton->TakeWidget();
		TestTrue(TEXT("WBP opt-out keeps its local style when the registered preset changes"), LocalButton->GetStyle() == Authored);
	}

	auto* Unstyled = CreateWidget<UPDButtonBase>(Context.Instance, Class);
	FindFProperty<FObjectPropertyBase>(Unstyled->GetClass(), TEXT("Style"))->SetObjectPropertyValue_InContainer(Unstyled, nullptr);
	Unstyled->SetPresentationStyle(Override);
	Unstyled->SetPresentationStyle(nullptr);
	TestTrue(TEXT("An originally empty preset resets cached brushes to CommonUI defaults"), Unstyled->GetStyle()->GetClass() == UCommonButtonStyle::StaticClass());

	Button->SetIsSelectable(false);
	TestTrue(TEXT("Saved button defaults separate navigation focus from mouse clicks"), Button->bAccentNavigationFocusOnly);
	Button->bUseAuthoredInteractionFx = true;
	auto* Image = Cast<UImage>(Button->GetWidgetFromName(TEXT("FX_Interaction")));
	if (TestNotNull(TEXT("Focus regression exercises the authored accent"), Image))
	{
		auto* Effect = Image->GetDynamicMaterial();
		if (!TestNotNull(TEXT("Focus regression uses a real accent material"), Effect)) return false;
		(Button->* &FPDButtonFocusAccess::NativeOnAddedToFocusPath)(FFocusEvent(EFocusCause::Mouse, 0));
		(Button->* &FPDButtonFocusAccess::NativeOnUnhovered)();
		TestEqual(TEXT("Mouse-click focus does not latch hover after leaving"), Effect->K2_GetScalarParameterValue(TEXT("Attention")), 0.f);
		(Button->* &FPDButtonFocusAccess::NativeOnAddedToFocusPath)(FFocusEvent(EFocusCause::Navigation, 0));
		TestEqual(TEXT("Navigation still receives a visible focus accent"), Effect->K2_GetScalarParameterValue(TEXT("Attention")), 1.f);
		Button->SetIsEnabled(false);
		TestFalse(TEXT("Disabling a focused button clears its accent"), Image->IsVisible());
		Button->SetIsEnabled(true);
		TestEqual(TEXT("Re-enabling restores the current navigation state"), Effect->K2_GetScalarParameterValue(TEXT("Attention")), 1.f);
		(Button->* &FPDButtonFocusAccess::NativeOnRemovedFromFocusPath)(FFocusEvent(EFocusCause::Cleared, 0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIInventoryStateStyleTest, "PADO.UI.StyleOwnership.InventoryStateRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDUIInventoryStateStyleTest::RunTest(const FString&)
{
	PDUIStyleTests::FContext Context;
	UClass* Class = PDUIStyleTests::Load(TEXT("/Game/PADO/UI/Inventory/WBP_EquipmentSlot"));
	if (!TestNotNull(TEXT("Equipment slot WBP"), Class)) return false;
	auto* Slot = CreateWidget<UPDEquipmentSlotWidget>(Context.Instance, Class);
	auto* Template = Cast<UWidgetBlueprintGeneratedClass>(Class)->GetWidgetTreeArchetype();
	auto* Expected = Cast<UBorder>(Template->FindWidget(TEXT("Border_Slot")));
	auto* Actual = Cast<UBorder>(Slot->GetWidgetFromName(TEXT("Border_Slot")));
	if (!TestNotNull(TEXT("Authored slot border"), Expected) || !TestNotNull(TEXT("Runtime slot border"), Actual)) return false;
	Slot->TakeWidget();
	const FSlateBrush RestingBrush = Actual->Background;
	TestEqual(TEXT("Shared tint retains the WBP outline width"), RestingBrush.OutlineSettings.Width, Expected->Background.OutlineSettings.Width);
	const FPDItemInstance Item;
	Slot->SetItem(&Item, true);
	Slot->SetItem(nullptr, false);
	TestEqual(TEXT("State reset restores the authored slot tint"), Actual->GetBrushColor(), Expected->GetBrushColor());
	TestTrue(TEXT("State reset restores the resting brush with its shared tint"), Actual->Background == RestingBrush);
	if (auto* Label = Cast<UBorder>(Slot->GetWidgetFromName(TEXT("Border_Label"))))
	{
		const auto* ExpectedLabel = Cast<UBorder>(Template->FindWidget(TEXT("Border_Label")));
		TestEqual(TEXT("Held state reset restores the authored label tint"), Label->GetBrushColor(), ExpectedLabel->GetBrushColor());
	}

	auto* TradeHost = CreateWidget<UPDNPCTradeWidget>(Context.Instance, UPDNPCTradeWidget::LoadStationScreenClass());
	const UPDInventoryPresentation& Trade = PDInventoryUI::GetPresentation(TradeHost);
	UClass* ItemClass = Trade.ItemClass.LoadSynchronous();
	if (!TestNotNull(TEXT("NPC inventory item WBP"), ItemClass)) return false;
	auto* Tile = CreateWidget<UPDInventoryItemWidget>(TradeHost, ItemClass);
	auto* TileBorder = Cast<UBorder>(Tile->GetWidgetFromName(TEXT("Border_Background")));
	Tile->Setup(nullptr, Item, 0, 80.f, false);
	const FSlateBrush AuthoredBrush = TileBorder->Background;
	Tile->SetPreviewHovered(true);
	Tile->TakeWidget();
	TestTrue(TEXT("Hover keeps the authored frame"), TileBorder->Background == AuthoredBrush);
	TestTrue(TEXT("Hover leaves the interaction material hidden"), !Tile->GetWidgetFromName(TEXT("FX_Interaction"))->IsVisible());
	Tile->SetPreviewHovered(false);
	TestTrue(TEXT("Hover reset restores the authored item outline"), TileBorder->Background == AuthoredBrush);

	UClass* TooltipClass = Trade.TooltipClass.LoadSynchronous();
	if (!TestNotNull(TEXT("NPC tooltip WBP"), TooltipClass)) return false;
	auto* Tooltip = CreateWidget<UPDItemTooltipWidget>(TradeHost, TooltipClass);
	auto* Name = Cast<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("Text_Name")));
	Tooltip->TakeWidget();
	const FSlateColor AuthoredNameColor = Name->GetColorAndOpacity();
	Tooltip->Configure(Item);
	Tooltip->TakeWidget();
	TestTrue(TEXT("Tooltip data refresh preserves authored name color"), Name->GetColorAndOpacity() == AuthoredNameColor);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryPresentationContextTest, "PADO.UI.Inventory.Presentation.ContextAndGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryPresentationContextTest::RunTest(const FString&)
{
	PDUIStyleTests::FContext Context;
	const auto* Settings = GetDefault<UPDInventoryUISettings>();
	const auto* Main = Settings->MainPresentation.LoadSynchronous();
	const auto* Trade = Settings->TradePresentation.LoadSynchronous();
	if (!TestNotNull(TEXT("Main presentation"), Main) || !TestNotNull(TEXT("Trade presentation"), Trade)) return false;
	auto* Host = CreateWidget<UPDNPCTradeWidget>(Context.Instance, UPDNPCTradeWidget::LoadStationScreenClass());
	UClass* SharedClass = Main->GridClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Shared grid"), SharedClass)) return false;
	auto* MainGrid = CreateWidget<UPDInventorySlotGridWidget>(Context.Instance, SharedClass);
	// The exact same WBP remains trade-presented even though its class is in the original Inventory folder.
	auto* TradeGrid = CreateWidget<UPDInventorySlotGridWidget>(Host, SharedClass);
	TestTrue(TEXT("Standalone WBP uses the project default presentation"), &PDInventoryUI::GetPresentation(MainGrid) == Main);
	TestTrue(TEXT("Host context wins independently of the WBP folder"), &PDInventoryUI::GetPresentation(TradeGrid) == Trade);
	const auto CheckGeometry = [this](UPDInventorySlotGridWidget* Grid, const UPDInventoryPresentation& Presentation)
	{
		FPDItemContainerEntry Entry;
		Entry.SlotIndex = 0; Entry.Item.Quantity = 1;
		Grid->RefreshEntries({Entry}, 5, Presentation.CellSize);
		Grid->TakeWidget();
		TestEqual(TEXT("Columns come from the chosen presentation"), Grid->GetColumns(), Presentation.GridColumns);
		const auto* Cells = Cast<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Cells")));
		const auto* Items = Cast<UCanvasPanel>(Grid->GetWidgetFromName(TEXT("Canvas_Items")));
		if (!TestNotNull(TEXT("Cells"), Cells) || !TestNotNull(TEXT("Items"), Items)) return;
		if (!TestTrue(TEXT("Real cells and item are generated"), Cells->GetChildrenCount() == 5 && Items->GetChildrenCount() > 0)) return;
		const auto* CellSlot = Cast<UCanvasPanelSlot>(Cells->GetChildAt(0)->Slot);
		TestEqual(TEXT("Empty cell retains its configured paint size"), CellSlot->GetSize(), FVector2D(Presentation.GetCellPaintSize(Presentation.CellSize)));
		for (UWidget* Child : Items->GetAllChildren())
		{
			const auto* Item = Cast<UPDInventoryItemWidget>(Child);
			if (!Item) continue;
			TestTrue(TEXT("Generated item inherits its grid presentation"), &PDInventoryUI::GetPresentation(Item) == &Presentation);
			TestEqual(TEXT("Item retains its configured paint size"), CastChecked<UCanvasPanelSlot>(Item->Slot)->GetSize(), FVector2D(Presentation.GetItemPaintSize(Presentation.CellSize)));
			if (const UWidget* Tooltip = Item->GetToolTip())
				TestTrue(TEXT("Generated tooltip inherits the same presentation"), &PDInventoryUI::GetPresentation(Tooltip) == &Presentation);
		}
	};
	CheckGeometry(MainGrid, *Main);
	CheckGeometry(TradeGrid, *Trade);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventorySharedVariantsTest, "PADO.UI.Inventory.Presentation.SharedVariants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventorySharedVariantsTest::RunTest(const FString&)
{
	PDUIStyleTests::FContext Context;
	const auto* Settings = GetDefault<UPDInventoryUISettings>();
	const auto* Main = Settings->MainPresentation.LoadSynchronous();
	const auto* Trade = Settings->TradePresentation.LoadSynchronous();
	if (!TestNotNull(TEXT("Main presentation"), Main) || !TestNotNull(TEXT("Trade presentation"), Trade)) return false;
	TestTrue(TEXT("Both presentations share section structure"), Main->SectionClass == Trade->SectionClass);
	TestTrue(TEXT("Both presentations share grid structure"), Main->GridClass == Trade->GridClass);
	TestTrue(TEXT("Both presentations share cell structure"), Main->CellClass == Trade->CellClass);
	TestTrue(TEXT("Both presentations share item structure"), Main->ItemClass == Trade->ItemClass);
	TestTrue(TEXT("Both presentations share action-menu structure"), Main->ActionMenuClass == Trade->ActionMenuClass);
	TestTrue(TEXT("Both presentations share tooltip structure"), Main->TooltipClass == Trade->TooltipClass);
	auto* Host = CreateWidget<UPDNPCTradeWidget>(Context.Instance, UPDNPCTradeWidget::LoadStationScreenClass());
	const TArray<UClass*> Classes = {Main->SectionClass.LoadSynchronous(), Main->GridClass.LoadSynchronous(), Main->CellClass.LoadSynchronous(),
		Main->ItemClass.LoadSynchronous(), Main->ActionMenuClass.LoadSynchronous(), Main->TooltipClass.LoadSynchronous()};
	int32 Compared = 0;
	for (const FPDInventoryPartAppearance& Part : Trade->Appearance)
	{
		UClass* Class = nullptr;
		for (UClass* Candidate : Classes) if (Candidate && Candidate->IsChildOf(Part.WidgetClass)) { Class = Candidate; break; }
		if (!TestNotNull(TEXT("Configured style has a shared WBP"), Class)) continue;
		auto* Widget = CreateWidget<UUserWidget>(Host, Class);
		Widget->TakeWidget();
		for (const FPDInventoryWidgetAppearance& Expected : Part.Widgets)
		{
			UWidget* Actual = Widget->GetWidgetFromName(Expected.WidgetName);
			if (!TestNotNull(TEXT("Configured style target exists"), Actual)) continue;
			if (const auto* Text = Cast<UTextBlock>(Actual))
			{
				if (Expected.bOverrideFont) TestTrue(TEXT("Trade font applies to shared structure"), Text->GetFont() == Expected.Font);
				if (Expected.bOverrideTextColor) TestTrue(TEXT("Trade text color applies to shared structure"), Text->GetColorAndOpacity() == Expected.TextColor);
			}
			if (const auto* Border = Cast<UBorder>(Actual))
			{
				if (Expected.bOverrideBrush) TestTrue(TEXT("Trade brush applies to shared structure"), Border->Background == Expected.Brush);
				if (Expected.bOverrideBrushColor) TestEqual(TEXT("Trade tint applies to shared structure"), Border->GetBrushColor(), Expected.BrushColor);
			}
			++Compared;
		}
	}
	TestTrue(TEXT("Authored trade variants are exercised"), Compared > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIFeedbackOwnershipTest, "PADO.UI.StyleOwnership.FeedbackSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDUIFeedbackOwnershipTest::RunTest(const FString&)
{
	const auto* Class = LoadClass<UPDPrimaryLayoutWidget>(nullptr, TEXT("/Game/PADO/UI/WBP_PrimaryLayout.WBP_PrimaryLayout_C"));
	if (!TestNotNull(TEXT("Authored local UI root loads"), Class)) return false;
	const UObject* Defaults = Class->GetDefaultObject();
	for (const FName Name : {FName(TEXT("QuestAcceptSound")), FName(TEXT("QuestCompleteSound"))})
	{
		const auto* Field = FindFProperty<FObjectPropertyBase>(Class, Name);
		if (TestNotNull(TEXT("Sound reference is an editable view setting"), Field))
		{
			TestTrue(TEXT("Sound can be edited in the root WBP"), Field->HasAnyPropertyFlags(CPF_Edit));
			TestNotNull(TEXT("Authored sound has a hard reference for cooking"), Field->GetObjectPropertyValue_InContainer(Defaults));
		}
		TestNull(TEXT("Service ViewModel owns no sound assets"), FindFProperty<FProperty>(UPDServiceViewModel::StaticClass(), Name));
	}
	const auto* Volume = FindFProperty<FFloatProperty>(Class, TEXT("QuestSoundVolume"));
	if (TestNotNull(TEXT("Feedback volume belongs to the view"), Volume))
		TestTrue(TEXT("The authored volume enables feedback"), Volume->GetPropertyValue_InContainer(Defaults) > 0.f);
	return true;
}

#endif
