// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "PDLoadingScreenWidget.generated.h"

class UCommonTextBlock;
class UPDRaidResultWidget;
class SBox;

/**
 * 맵을 옮기는 동안 화면 전체를 덮는 로딩창이다. 맵에 묶이지 않도록 UPDLoadingScreenSubsystem이 화면 위층에 직접 올린다.
 * 배경은 테마의 LoadingBackground → MenuBackground → Surface 색 순서로 쓰고, 왼쪽 아래에 도착지 문구와 로딩 표시를 둔다.
 */
UCLASS(Blueprintable)
class PADO_API UPDLoadingScreenWidget : public UPDUserWidget
{
	GENERATED_BODY()

public:
	/** 도착지 문구(예: 정거장으로 이동하는 중)를 바꾼다. */
	void SetDestinationText(const FText& InText);
	void SetRaidResult(TOptional<bool> bExtracted);
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

	/** ST_Loading String Table 문구다. */
	static FText Text(const TCHAR* Key);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	friend class FPDRaidResultTransitionTest;
	void RefreshRaidResultSlot();

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonTextBlock> TitleText;

	UPROPERTY(Transient)
	TObjectPtr<UPDRaidResultWidget> RaidResultCard;

	TSharedPtr<SBox> RaidResultSlot;
	FText DestinationText;
};
