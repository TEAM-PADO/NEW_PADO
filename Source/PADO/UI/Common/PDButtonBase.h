// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "UI/Common/PDUIAccentMotion.h"
#include "PDButtonBase.generated.h"

class UCommonTextBlock;
class UMaterialInterface;
enum class EPDQuestMarker : uint8;

/**
 * PADO UI 공용 버튼이다. 표시 문구는 String Table 항목을 ButtonText에 지정해 로컬라이징한다.
 * 스타일은 이 클래스를 부모로 한 WBP 한 곳에서 관리한다.
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDButtonBase : public UCommonButtonBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	void SetButtonText(const FText& InText);
	/** Presentation only; quest eligibility comes from the existing service rules. */
	void SetQuestNotification(EPDQuestMarker Marker, bool bShowReadyAsDot = false);

	/** 화면에서 명시한 스타일이다. 비우면 WBP의 Style로 돌아간다. WBP에 Style이 없으면 켜 둔 공통 테마, 그것도 없으면 CommonUI 기본 스타일을 쓴다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	void SetPresentationStyle(TSubclassOf<UCommonButtonStyle> InStyle);

	/** 켠 버튼만 공통 글자 테마를 사용한다. WBP의 Style은 공통 테마보다 우선한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bApplyUITheme = false;

	/** Opt-in for authored station buttons; font size and layout remain in WBP. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bUseStyleTextColor = false;
	/** Opt in when the assigned CommonUI style owns the label's font as well as its colour. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bUseStyleTextFont = false;
	/** Optional per-control effect preset; the WBP image remains the default owner. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme")
	TObjectPtr<UMaterialInterface> InteractionMaterialOverride;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bUseAuthoredInteractionFx = false;
	/** Keep pointer-click focus from latching a hover accent on opt-in controls. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bAccentNavigationFocusOnly = true;
	/** Optional rounded interaction contour, expressed as a fraction of the rendered button height. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI|Theme", meta = (ClampMin = "0", ClampMax = "0.5"))
	float InteractionCornerRatio = 0.f;
	/** Optional keycap in button templates that provide Border_Shortcut and Text_Shortcut. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI")
	FText ShortcutKey;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override;
	virtual void NativePreConstruct() override;
	virtual void NativeOnCurrentTextStyleChanged() override;
	virtual void NativeOnHovered() override;
	virtual void NativeOnUnhovered() override;
	virtual void NativeOnSelected(bool bBroadcast) override;
	virtual void NativeOnDeselected(bool bBroadcast) override;
	virtual void NativeOnEnabled() override;
	virtual void NativeOnDisabled() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent) override;

	/** 버튼에 표시할 문구다. String Table 항목을 지정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|UI")
	FText ButtonText;

private:
	void RefreshPresentationStyle();
	void RefreshButtonText();

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Text_Label;
	UPROPERTY(Transient)
	TSubclassOf<UCommonButtonStyle> PresentationStyle;
	UPROPERTY(Transient)
	TSubclassOf<UCommonButtonStyle> AuthoredStyle;
	bool bCapturedAuthoredStyle = false;
	FPDUIAccentMotion AccentMotion;
	bool bInteractionFocus = false;
	uint8 QuestNotificationState = 0;
	bool bQuestNotificationUsesCheck = false;
	FText QuestNotificationOriginalToolTip;
};
