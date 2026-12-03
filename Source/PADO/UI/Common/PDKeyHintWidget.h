#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "UI/Common/PDUserWidget.h"
#include "PDKeyHintWidget.generated.h"

class UPDInputKeyWidget;
class UTextBlock;

/**
 * 키 안내 한 칸이다: [이름] [키캡]. HUD·화면 어디서든 같은 모양으로 재사용한다.
 * 모양은 이 클래스를 부모로 둔 WBP(예: WBP_RaidHUD_KeyHint)가 정한다. 자식 이름 "KeyIcon"(UPDInputKeyWidget)과
 * "LabelText"(UTextBlock)만 지키면 된다. WBP 레이아웃이 비어 있으면 최소 레이아웃을 만든다.
 */
UCLASS(Blueprintable)
class PADO_API UPDKeyHintWidget : public UPDUserWidget
{
	GENERATED_BODY()

public:
	/** 같은 값이면 아무것도 바꾸지 않는다. 매 프레임 불러도 된다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI|KeyHint")
	void SetHint(FKey InKey, const FText& InLabel);

	FKey GetKey() const { return DisplayedKey; }
	const FText& GetLabel() const { return DisplayedLabel; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPDInputKeyWidget> KeyIcon;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> LabelText;

	/** 디자이너 미리보기용 값이다. 게임에서는 SetHint가 덮어쓴다. */
	UPROPERTY(EditAnywhere, Category = "PADO|UI|KeyHint")
	FKey PreviewKey = EKeys::M;
	UPROPERTY(EditAnywhere, Category = "PADO|UI|KeyHint")
	FText PreviewLabel = NSLOCTEXT("PDKeyHint", "PreviewLabel", "지도");

private:
	void BuildDefaultLayout();
	void ApplyHint();

	FKey DisplayedKey;
	FText DisplayedLabel;
	bool bHasHint = false;
};
