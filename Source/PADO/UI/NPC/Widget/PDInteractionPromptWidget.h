// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "PDInteractionPromptWidget.generated.h"

class UCommonTextBlock;
class UHorizontalBox;

/**
 * NPC 이름·대화 안내와 상자·바닥 아이템의 E 안내가 공유하는 카드다. 입력을 받지 않는다.
 * 화면 공간에 올리므로 테마 글꼴 크기를 그대로 쓴다.
 */
UCLASS(Blueprintable)
class PADO_API UPDInteractionPromptWidget : public UPDUserWidget
{
	GENERATED_BODY()

public:
	UPDInteractionPromptWidget(const FObjectInitializer& ObjectInitializer);
	UPROPERTY(EditDefaultsOnly, Category = "PADO|NPC|Layout") TSubclassOf<UUserWidget> LayoutClass;

	/** 이름을 표시한다. 비우면 이름 줄을 숨긴다. */
	void SetName(const FText& Name);
	/** 이름 위에 의뢰 표시("!" 수락 가능, "?" 제출 가능)를 보인다. 비우면 숨긴다. */
	void SetMarker(const FText& Marker);
	FText GetMarker() const;
	/** 행동 안내(키 + 행동)를 보이거나 숨긴다. */
	void SetPrompt(const FText& Action, bool bShow);
	bool IsPromptVisible() const;

	/** ST_NPC String Table 문구다. */
	static FText Text(const TCHAR* Key);
	/** NPC 문구표(ST_NPC)의 ID다. 키가 있는지 확인할 때 쓴다. */
	static FName GetTableId();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;

private:
	friend class FPDLootInteractionPromptTest;
	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> MarkerText;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> NameText;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> PromptRow;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> ActionText;
};
