// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PDItemStatRowWidget.generated.h"

class UTextBlock;
class UPDProgressBar;
struct FPDItemStatLine;

/**
 * 상세 패널·툴팁의 능력치 한 줄이다(이름 · 막대 · 값).
 * 글자·막대 모양과 색은 WBP가 정하고, C++은 값·칸 수·최고치 강조만 넘긴다.
 *
 *   Text_Label (TextBlock, 필수)       : 능력치 이름
 *   Text_Value (TextBlock, 선택)       : 수치와 단위
 *   Bar_Stat   (PD Progress Bar, 선택) : 막대. 칸 수는 줄마다 바뀌므로 WBP의 Segments 값은 무시한다
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDItemStatRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetStat(const FPDItemStatLine& Line);

	/** 분류 기준 최고치에 닿은 막대의 채움 색이다. 알파 0이면 WBP에 놓인 색을 그대로 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|Stat")
	FLinearColor HighlightFillColor = FLinearColor(0.f, 0.f, 0.f, 0.f);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Label;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Text_Value;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UPDProgressBar> Bar_Stat;

private:
	FLinearColor AuthoredFillColor = FLinearColor::White;
};
