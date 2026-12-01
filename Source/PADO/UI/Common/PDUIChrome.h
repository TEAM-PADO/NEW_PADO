#pragma once

#include "CoreMinimal.h"
#include "PDUIChrome.generated.h"

class UUserWidget;
class UWidget;
class UCommonButtonStyle;
struct FSlateBrush;

UENUM(BlueprintType)
enum class EPDUIChromeColor : uint8
{
	None,
	Panel,
	RecessedPanel,
	Slot,
	Line,
	SelectionOutline,
	Text,
	SecondaryText,
	LightPanel,
	LightInset,
	LightLine,
	OnLightText,
	OnLightSecondaryText,
	HUDSlotOutline,
	NPCSceneBackdrop,
	QuietAction,
	LightAction,
	PlayAction,
	SettingsRow,
	SettingsRowHover
};

UENUM(BlueprintType)
enum class EPDUIChromeButton : uint8
{
	None,
	Purchase,
	StationPurchase,
	ShopFilter,
	Utility,
	Back,
	InventoryPrimary,
	StationSecondary,
	StationNavigation,
	QuestFilter,
	CraftQuantity,
	FrontEndPrimary,
	FrontEndSecondary,
	SettingsAction,
	SettingsAccent,
	SettingsBack,
	SettingsTab,
	StationPrimary,
	StationButton,
	StationDetail,
	QuantityPrimary,
	QuantitySecondary,
	StationTopNavigation,
	SettingsShortcut,
	RaidContinue,
	JournalConfirm,
	QuestCompact,
	StorageAction,
	StationFooterQuiet,
	StationFooterLight,
	SettingsExitAction,
	QuestAccept
};

/** Roles assigned in a WBP. None keeps the value authored in the Designer. */
USTRUCT()
struct FPDUIChromeBinding
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FName WidgetName;
	UPROPERTY(EditAnywhere) EPDUIChromeColor Fill = EPDUIChromeColor::None;
	UPROPERTY(EditAnywhere) EPDUIChromeColor Outline = EPDUIChromeColor::None;
	UPROPERTY(EditAnywhere) EPDUIChromeColor FocusedOutline = EPDUIChromeColor::None;
	/** Optional hover and press colors for the Designer-authored control style. */
	UPROPERTY(EditAnywhere) EPDUIChromeColor HoveredFill = EPDUIChromeColor::None;
	UPROPERTY(EditAnywhere) EPDUIChromeColor PressedFill = EPDUIChromeColor::None;
	UPROPERTY(EditAnywhere) EPDUIChromeColor Text = EPDUIChromeColor::None;
	/** Progress fill, slider thumb, checkbox glyphs or dropdown arrow. */
	UPROPERTY(EditAnywhere) EPDUIChromeColor Indicator = EPDUIChromeColor::None;
	UPROPERTY(EditAnywhere) EPDUIChromeButton Button = EPDUIChromeButton::None;
	/** Shares the inner padding and outline width of a detail panel. Applies to Borders. */
	UPROPERTY(EditAnywhere) bool bUseDetailPanelMetrics = false;
};

USTRUCT()
struct FPDUIChromeBindings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, meta = (TitleProperty = "WidgetName"))
	TArray<FPDUIChromeBinding> Widgets;

	void Apply(UUserWidget& Widget) const;
	static TSubclassOf<UCommonButtonStyle> ResolveButton(const UWidget& Widget, EPDUIChromeButton Role);
	static FLinearColor ResolveColor(EPDUIChromeColor Role, const FLinearColor& Fallback, const UWidget* Widget = nullptr);
	static void TintBrush(FSlateBrush& Brush, const FLinearColor* Fill, const FLinearColor* Outline);
};

/** Stateful strokes are separate from the brush used at rest. */
USTRUCT()
struct FPDUIChromeSelection
{
	GENERATED_BODY()

	/** None uses the authored stroke. */
	UPROPERTY(EditAnywhere, meta = (EditCondition = "!bOverrideColor"))
	EPDUIChromeColor Role = EPDUIChromeColor::SelectionOutline;

	UPROPERTY(EditAnywhere, meta = (InlineEditConditionToggle))
	bool bOverrideColor = false;

	UPROPERTY(EditAnywhere, meta = (EditCondition = "bOverrideColor"))
	FLinearColor Color = FLinearColor::Transparent;

	FLinearColor Resolve(const UWidget& Widget, const FLinearColor& Fallback) const;
};
