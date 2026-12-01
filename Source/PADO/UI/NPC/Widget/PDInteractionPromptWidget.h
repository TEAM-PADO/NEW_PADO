// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "PDInteractionPromptWidget.generated.h"

class UCommonTextBlock;
class UHorizontalBox;
class ULocalPlayer;
class UPDInputKeyWidget;
class USizeBox;

/**
 * NPC 대화와 레이드 전리품 안내의 이름, 키, 행동을 각 레이아웃에 연결한다.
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
	void SetPrompt(const FText& Action, bool bShow, bool bShowKey = true);
	void RefreshInteractionKey(const ULocalPlayer* LocalPlayer);
	bool IsPromptVisible() const;
	void FitLootDetailsToViewport(const FVector2D& MarkerPosition, const FVector2D& ViewportSize, float Margin);

	/** ST_NPC String Table 문구다. */
	static FText Text(const TCHAR* Key);
	/** NPC 문구표(ST_NPC)의 ID다. 키가 있는지 확인할 때 쓴다. */
	static FName GetTableId();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	friend class FPDLootInteractionPromptTest;
	void UpdateKeyPresentation();
	void RefreshLootMarkerWidth();
	TWeakObjectPtr<USizeBox> SizedLootMarker;
	float AuthoredLootMarkerWidth = 0.f;
	FKey InteractionKey;
	bool bWantsKey = false;
	UPROPERTY(Transient)
	TObjectPtr<UPDInputKeyWidget> PromptKey;
	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> MarkerText;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> NameText;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> PromptRow;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> ActionText;

	UPROPERTY(Transient)
	TObjectPtr<UCommonTextBlock> LootKeyText;
};
