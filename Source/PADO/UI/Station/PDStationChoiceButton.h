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
private:
	UPROPERTY(Transient) TObjectPtr<class UBorder> Outline;
	UPROPERTY(Transient) TObjectPtr<class UImage> Art;
	UPROPERTY(Transient) TObjectPtr<class UCommonTextBlock> TitleText;
	UPROPERTY(Transient) TObjectPtr<class UCommonTextBlock> SubtitleText;
	UPROPERTY(Transient) FSlateBrush ImageBrush;
	FText TitleLabel, SubtitleLabel;
};
