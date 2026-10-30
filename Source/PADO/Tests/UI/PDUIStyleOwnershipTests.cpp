// Copyright PADO. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "CommonInputSettings.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ICommonInputModule.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDItemTooltipWidget.h"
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
		TEXT("/Game/PADO/UI/Inventory/WBP_ItemTooltip"),
		TEXT("/Game/PADO/UI/NPC/InventoryShared/WBP_InventorySection"),
		TEXT("/Game/PADO/UI/NPC/InventoryShared/WBP_InventoryCell"),
		TEXT("/Game/PADO/UI/NPC/InventoryShared/WBP_ItemActionMenu"),
		TEXT("/Game/PADO/UI/NPC/InventoryShared/WBP_ItemTooltip")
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
		int32 ComparedTexts = 0;
		GeneratedClass->GetWidgetTreeArchetype()->ForEachWidget([&](UWidget* Template)
		{
			const auto* Expected = Cast<UTextBlock>(Template);
			const auto* Actual = Cast<UTextBlock>(Widget->GetWidgetFromName(Template->GetFName()));
			if (!Expected) return;
			if (!TestNotNull(TEXT("Authored text remains in the runtime tree"), Actual)) return;
			++ComparedTexts;
			const FString Label = FString::Printf(TEXT("%s / %s"), Path, *Template->GetName());
			TestTrue(Label + TEXT(" keeps authored font"), Actual->GetFont() == Expected->GetFont());
			TestTrue(Label + TEXT(" keeps authored color"), Actual->GetColorAndOpacity() == Expected->GetColorAndOpacity());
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
	UClass* Class = PDUIStyleTests::Load(TEXT("/Game/PADO/UI/Common/WBP_PDButton"));
	if (!TestNotNull(TEXT("Button WBP"), Class)) return false;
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
	auto* Text = Tree->ConstructWidget<UTextBlock>(); Column->AddChild(Text);
	auto* ForeignText = Foreign->WidgetTree->ConstructWidget<UTextBlock>(); Column->AddChild(ForeignText);
	const FSlateFontInfo ForeignFont = ForeignText->GetFont();
	const FSlateColor ForeignColor = ForeignText->GetColorAndOpacity();
	auto* Theme = NewObject<UPDUITheme>();
	Theme->BodyFontSize = 41; Theme->Foreground = FLinearColor(.13f, .27f, .39f);
	UPDUITheme::Apply(Owner, Theme);
	TestEqual(TEXT("Explicit theme updates owned text"), Text->GetFont().Size, 41.f);
	TestTrue(TEXT("Explicit theme applies owned color"), Text->GetColorAndOpacity() == FSlateColor(Theme->Foreground));
	TestEqual(TEXT("Theme keeps authored width"), Size->GetWidthOverride(), 713.f);
	TestEqual(TEXT("Theme keeps authored height"), Size->GetHeightOverride(), 419.f);
	TestTrue(TEXT("Theme keeps authored padding"), Border->GetPadding() == Padding);
	TestTrue(TEXT("Theme does not cross a foreign WidgetTree"), ForeignText->GetFont() == ForeignFont && ForeignText->GetColorAndOpacity() == ForeignColor);
	return true;
}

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
	Button->bApplyUITheme = true;
	Button->TakeWidget();
	TestTrue(TEXT("Authored Style wins over shared theme"), Button->GetStyle() == Authored);
	const auto* Label = Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Text_Label")));
	if (TestNotNull(TEXT("Button label"), Label))
		TestEqual(TEXT("Opted-in text still follows the shared theme"), Label->GetFont().Size, static_cast<float>(UPDUITheme::Resolve(Button)->BodyFontSize));
	Button->SetPresentationStyle(Override);
	TestTrue(TEXT("Explicit presentation override wins"), Button->GetStyle()->GetClass() == Override);
	Button->ReleaseSlateResources(true); Button->TakeWidget();
	TestTrue(TEXT("Explicit override survives reconstruction"), Button->GetStyle()->GetClass() == Override);
	Button->SetPresentationStyle(nullptr);
	TestTrue(TEXT("Clearing override restores the authored Style"), Button->GetStyle() == Authored);

	auto* Unstyled = CreateWidget<UPDButtonBase>(Context.Instance, Class);
	FindFProperty<FObjectPropertyBase>(Unstyled->GetClass(), TEXT("Style"))->SetObjectPropertyValue_InContainer(Unstyled, nullptr);
	Unstyled->SetPresentationStyle(Override);
	Unstyled->SetPresentationStyle(nullptr);
	TestTrue(TEXT("An originally empty preset resets cached brushes to CommonUI defaults"), Unstyled->GetStyle()->GetClass() == UCommonButtonStyle::StaticClass());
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
	const FPDItemInstance Item;
	Slot->SetItem(&Item, true);
	Slot->SetItem(nullptr, false);
	TestEqual(TEXT("State reset restores the authored slot tint"), Actual->GetBrushColor(), Expected->GetBrushColor());
	TestTrue(TEXT("State reset restores the authored brush"), Actual->Background == Expected->Background);
	if (auto* Label = Cast<UBorder>(Slot->GetWidgetFromName(TEXT("Border_Label"))))
	{
		const auto* ExpectedLabel = Cast<UBorder>(Template->FindWidget(TEXT("Border_Label")));
		TestEqual(TEXT("Held state reset restores the authored label tint"), Label->GetBrushColor(), ExpectedLabel->GetBrushColor());
	}

	UClass* ItemClass = PDUIStyleTests::Load(TEXT("/Game/PADO/UI/NPC/InventoryShared/WBP_InventoryItem"));
	if (!TestNotNull(TEXT("NPC inventory item WBP"), ItemClass)) return false;
	auto* Tile = CreateWidget<UPDInventoryItemWidget>(Context.Instance, ItemClass);
	auto* TileBorder = Cast<UBorder>(Tile->GetWidgetFromName(TEXT("Border_Background")));
	const FSlateBrush AuthoredBrush = TileBorder->Background;
	Tile->Setup(nullptr, Item, 0, 80.f, false);
	Tile->TakeWidget();
	Tile->SetPreviewHovered(true);
	Tile->SetPreviewHovered(false);
	TestTrue(TEXT("Hover reset restores the authored item outline"), TileBorder->Background == AuthoredBrush);

	UClass* TooltipClass = PDUIStyleTests::Load(TEXT("/Game/PADO/UI/NPC/InventoryShared/WBP_ItemTooltip"));
	if (!TestNotNull(TEXT("NPC tooltip WBP"), TooltipClass)) return false;
	auto* Tooltip = CreateWidget<UPDItemTooltipWidget>(Context.Instance, TooltipClass);
	auto* Name = Cast<UTextBlock>(Tooltip->GetWidgetFromName(TEXT("Text_Name")));
	const FSlateColor AuthoredNameColor = Name->GetColorAndOpacity();
	Tooltip->Configure(Item);
	Tooltip->TakeWidget();
	TestTrue(TEXT("Tooltip data refresh preserves authored name color"), Name->GetColorAndOpacity() == AuthoredNameColor);
	return true;
}

#endif
