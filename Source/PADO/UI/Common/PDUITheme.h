#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "InputCoreTypes.h"
#include "UI/Common/PDUIChrome.h"
#include "PDUITheme.generated.h"

class UWidget;
class UTexture2D;
class UCommonButtonStyle;
class UStringTable;

/**
 * 공통 외형을 관리한다. 각 WBP의 Shared Appearance에서 적용할 역할을 지정한다.
 * 화면 배치는 WBP에서, 공통 부품의 외형과 내부 여백은 테마에서 편집한다.
 * 프로젝트 기본 테마는 Project Settings > Game > PADO UI > Theme이고,
 * 화면(UPDActivatableWidget)이나 부품(UPDUserWidget)의 Theme Override로 일부만 다른 테마를 쓸 수 있다.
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

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Background") TSoftObjectPtr<UTexture2D> MenuBackground;
	/** 맵 이동 로딩창 배경이다. 비우면 MenuBackground, 그것도 없으면 Surface 색을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Background") TSoftObjectPtr<UTexture2D> LoadingBackground;

	/** 본문 글꼴이다. Font Family가 비어 있으면 위젯의 글꼴을 그대로 쓰고 크기만 바꾼다. 크기는 BodyFontSize를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Font") FSlateFontInfo BodyFont;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Font") int32 BodyFontSize = 18;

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

	/** WBP bindings select these roles. Brush artwork and base opacity stay in the Designer. */
	UPROPERTY(EditAnywhere, Category = "Shared Appearance")
	TMap<EPDUIChromeColor, FLinearColor> ChromeColors;

	/** Uniform inner padding applied by the project theme to bound detail panels. */
	UPROPERTY(EditAnywhere, Category = "Shared Appearance", meta = (ClampMin = "0"))
	float DetailPanelPadding = 24.f;

	/** Slate outline width for bound detail panels with a rounded-box brush. */
	UPROPERTY(EditAnywhere, Category = "Shared Appearance", meta = (ClampMin = "0"))
	float DetailPanelOutlineWidth = 1.f;

	/** WBP controls may opt into these CommonUI styles or keep their authored Style. */
	UPROPERTY(EditAnywhere, Category = "Shared Appearance")
	TMap<EPDUIChromeButton, TSubclassOf<UCommonButtonStyle>> ChromeButtonStyles;

	/** Shared replacements for widgets that use a Designer-authored style without a button role. */
	UPROPERTY(EditAnywhere, Category = "Shared Appearance")
	TMap<TSubclassOf<UCommonButtonStyle>, TSubclassOf<UCommonButtonStyle>> ButtonStyleOverrides;

	/** Hard reference also makes the menu's String Table discoverable during cooking. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Text") TObjectPtr<UStringTable> FrontEndTextTable;

	/** 프로젝트 기본 테마다. */
	static const UPDUITheme* Get();
	/** 위젯이 속한 화면·부품의 Theme Override를 바깥쪽으로 찾아 쓰고, 없으면 기본 테마를 쓴다. 항상 유효한 테마를 돌려준다. */
	static const UPDUITheme* Resolve(const UWidget* Widget);
};
