#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "InputCoreTypes.h"
#include "PDUITheme.generated.h"

class UUserWidget;
class UWidget;
class UTexture2D;
class UCommonButtonStyle;
class UStringTable;

USTRUCT()
struct FPDNPCTradeTheme
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "NPC Trade")
	bool bEnabled = false;

	UPROPERTY(EditAnywhere, Category = "NPC Trade", meta = (HideAlphaChannel))
	FLinearColor DetailBackground = FLinearColor::Black;

	UPROPERTY(EditAnywhere, Category = "NPC Trade")
	FLinearColor DetailText = FLinearColor::White;

	UPROPERTY(EditAnywhere, Category = "NPC Trade")
	FLinearColor DetailSecondaryText = FLinearColor::White;

	UPROPERTY(EditAnywhere, Category = "NPC Trade", meta = (HideAlphaChannel))
	FLinearColor DetailLine = FLinearColor::Black;

	UPROPERTY(EditAnywhere, Category = "NPC Trade", meta = (HideAlphaChannel))
	FLinearColor SelectedOfferOutline = FLinearColor::White;

	/** CommonUI styles keep the original brush geometry, padding, and sounds. */
	UPROPERTY(EditAnywhere, Category = "NPC Trade")
	TSubclassOf<UCommonButtonStyle> StationPurchaseButtonStyle;

	UPROPERTY(EditAnywhere, Category = "NPC Trade")
	TSubclassOf<UCommonButtonStyle> PurchaseButtonStyle;

	UPROPERTY(EditAnywhere, Category = "NPC Trade")
	TSubclassOf<UCommonButtonStyle> StationShopFilterStyle;
};

/**
 * 공통 디자인 값을 모아 둔 테마다. WBP의 Apply UI Theme을 켠 화면·부품만 자동 적용한다.
 * 기본 디자인과 크기·여백은 WBP가 소유한다. 테마를 켜도 자식 부품의 디자인은 그 부품이 결정한다.
 * 프로젝트 기본 테마는 Project Settings > Game > PADO UI > Theme이고,
 * 화면(UPDActivatableWidget)이나 부품(UPDUserWidget)의 Theme Override로 일부만 다른 테마를 쓸 수 있다.
 *
 * 위젯 이름으로 적용할 곳을 찾는다.
 * - Text_Title: 제목 글꼴·크기 / 이름에 Hint가 들어가거나 Text_Sub·Text_Desc·Text_Muted로 시작: 보조 글자색
 * - 그 밖의 TextBlock: 본문 글꼴·크기와 Foreground 색
 * - Border_Window·Border_Dialog: 창 배경 / Border_Row: 줄 배경 / Image_Dim: 창 뒤 어둡게
 * - Slider: 막대·손잡이 색
 */
UCLASS(BlueprintType)
class PADO_API UPDUITheme : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Panel = FLinearColor(.025f,.045f,.055f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Surface = FLinearColor(.045f,.075f,.085f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Accent = FLinearColor(0,.43f,.45f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Foreground = FLinearColor(.9f,.95f,.95f,1);
	/** 안내·보조 문구 색이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Muted = FLinearColor(.48f,.6f,.62f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Line = FLinearColor(.15f,.22f,.24f,1);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Dim = FLinearColor(0,0,0,.7f);
	/** Multiplies item artwork only; local frames, quantities and state tints remain authored. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Items") FLinearColor ItemIconTint = FLinearColor::White;
	/** 할 수 있음·놓을 수 있음을 알리는 색이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Positive = FLinearColor(.16f,.6f,.38f,1);
	/** 할 수 없음·놓을 수 없음을 알리는 색이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Color") FLinearColor Negative = FLinearColor(.72f,.18f,.16f,1);
	/** Shared interaction motion is editable in the same theme as the authored appearance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction", meta = (ClampMin = "0.001")) float InteractionDuration = .32f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction", meta = (ClampMin = "0.001")) float InteractionFocusSpeed = 10.f;

	/** Shared notice timing and offsets. Used by every station/raid feedback host. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Notices", meta = (ClampMin = "0")) float AcceptedNoticeSeconds = 4.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Notices", meta = (ClampMin = "0")) float ProgressNoticeSeconds = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Notices", meta = (ClampMin = "0")) float ServiceNoticeSeconds = 2.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Notices", meta = (ClampMin = "0")) float NoticeFadeInSeconds = .18f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Notices", meta = (ClampMin = "0")) float NoticeFadeOutSeconds = .25f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Notices") FVector2D NoticeEntranceOffset = FVector2D(0.f, -16.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tooltips", meta = (ClampMin = "0")) float TooltipEntranceSeconds = .12f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tooltips", meta = (ClampMin = "0", ClampMax = "1")) float TooltipStartOpacity = .45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tooltips", meta = (ClampMin = "0")) float TooltipEntrancePulse = .4f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tooltips") FVector2D TooltipCursorOffset = FVector2D(16.f,18.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tooltips", meta = (ClampMin = "0")) float TooltipScreenMargin = 8.f;
	/** Lists share these role presets without changing the existing compact/expanded layouts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lists") FMargin MemberRowPadding = FMargin(0.f, 0.f, 0.f, 10.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lists") FMargin PartyRowPadding = FMargin(0.f, 0.f, 0.f, 12.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lists") FMargin ResearchStepPadding = FMargin(0.f, 0.f, 8.f, 0.f);

	/** 창 배경 그림이다. Image가 비어 있으면 Panel 색으로 칠한다. 이미지를 넣을 때는 Draw As를 Box로 하고 Margin을 주면 모서리가 늘어나지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Background") FSlateBrush PanelImage;
	/** 줄·카드 배경 그림이다. Image가 비어 있으면 Surface 색으로 칠한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Background") FSlateBrush RowImage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Background") TSoftObjectPtr<UTexture2D> MenuBackground;
	/** 맵 이동 로딩창 배경이다. 비우면 MenuBackground, 그것도 없으면 Surface 색을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Background") TSoftObjectPtr<UTexture2D> LoadingBackground;

	/** 본문 글꼴이다. Font Family가 비어 있으면 위젯의 글꼴을 그대로 쓰고 크기만 바꾼다. 크기는 BodyFontSize를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Font") FSlateFontInfo BodyFont;
	/** 제목 글꼴이다. Font Family가 비어 있으면 본문 글꼴을 따른다. 크기는 TitleFontSize를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Font") FSlateFontInfo TitleFont;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Font") int32 BodyFontSize = 18;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Font") int32 TitleFontSize = 32;

	/** 키 안내의 공통 모양이다. 크기와 배치는 각 WBP의 PDInputKeyWidget에서 정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys") FLinearColor InputKeyFace = FLinearColor(.97f, .98f, 1.f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys") FLinearColor InputKeyShadow = FLinearColor(.43f, .49f, .53f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys") FLinearColor InputKeyInk = FLinearColor(.012f, .019f, .024f, 1.f);
	/** 글꼴 종류를 지정한다. 실제 크기는 키 높이 × InputKeyFontScale이며 비우면 기존 Bold 글꼴이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys") FSlateFontInfo InputKeyFont;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys", meta = (ClampMin = "0.1", ClampMax = "1")) float InputKeyFontScale = .43f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys", meta = (ClampMin = "0", ClampMax = "0.5")) float InputKeyCornerRatio = .16f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys", meta = (ClampMin = "0")) float InputKeyShadowRatio = .065f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys", meta = (ClampMin = "0")) float InputKeyMinimumShadow = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys", meta = (ClampMin = "0")) float InputKeyLabelPaddingRatio = .48f;
	/** Optional complete keycap artwork; an empty entry retains the existing generated glyph. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input Keys") TMap<FKey, FSlateBrush> InputKeyIcons;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Size") FVector2D MenuSize = FVector2D(1080,720);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Size") FVector2D MainMenuSize = FVector2D(1600,900);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Size") FVector2D MainMenuOffset = FVector2D(64,160);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Size") float MainMenuButtonWidth = 340;
	/** 기존 에셋 호환용 값이다. 설정 창 크기는 WBP의 SizeBox_Window에서 정하며 자동 테마는 이 값을 적용하지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "Size") FVector2D SettingsSize = FVector2D(1160,800);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Size") FMargin PanelPadding = FMargin(32,24);
	/** 기존 에셋 호환용 값이다. 설정 줄 높이는 WBP에서 정하며 자동 테마는 이 값을 적용하지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "Size") float RowHeight = 56;

	/** 버튼 모양(평소·올림·누름·비활성 그림과 여백)은 이 Common Button Style에서 바꾼다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Button") TSubclassOf<UCommonButtonStyle> ButtonStyle;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Button") TSubclassOf<UCommonButtonStyle> AccentButtonStyle;

	/** Shared color overrides for the NPC purchase UI. */
	UPROPERTY(EditAnywhere, Category = "NPC Trade", meta = (ShowOnlyInnerProperties))
	FPDNPCTradeTheme NPCTrade;

	/** Hard reference also makes the menu's String Table discoverable during cooking. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Text") TObjectPtr<UStringTable> FrontEndTextTable;

	/** 프로젝트 기본 테마다. */
	static const UPDUITheme* Get();
	/** 위젯이 속한 화면·부품의 Theme Override를 바깥쪽으로 찾아 쓰고, 없으면 기본 테마를 쓴다. 항상 유효한 테마를 돌려준다. */
	static const UPDUITheme* Resolve(const UWidget* Widget);
	/** 호출자가 테마 사용을 선택한 위젯에 적용한다. 해당 WidgetTree의 색·글꼴·배경만 변경하고 크기·여백과 다른 WidgetTree의 내용은 보존한다. */
	static void Apply(UUserWidget* Widget);
	static void Apply(UUserWidget* Widget, const UPDUITheme* Theme);
};
