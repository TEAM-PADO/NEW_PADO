#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDButtonBase.h"
#include "Styling/SlateBrush.h"
#include "PDStationChoiceButton.generated.h"

/** 캐릭터 카드와 맵 썸네일에 공용 CommonUI 초점·클릭·호버 동작을 사용한다. */
UCLASS()
class PADO_API UPDStationChoiceButton : public UPDButtonBase
{
	GENERATED_BODY()
public:
	void SetPresentation(const FSlateBrush& Brush, const FText& Title, const FText& Subtitle);
	void SetConfirmed(bool bConfirmed);
protected:
	virtual UCommonButtonInternalBase* ConstructInternalButton() override;
	virtual void NativePreConstruct() override;
	virtual void NativeOnHovered() override;
	virtual void NativeOnUnhovered() override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent) override;
private:
	void RefreshOutline();
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UBorder> Outline;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UImage> Art;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UCommonTextBlock> TitleText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UCommonTextBlock> SubtitleText;
	FLinearColor AuthoredOutlineColor=FLinearColor::White;
	bool bCapturedOutline=false;
	bool bConfirmed=false;
	UPROPERTY(Transient) FSlateBrush ImageBrush;
	FText TitleLabel, SubtitleLabel;
};
