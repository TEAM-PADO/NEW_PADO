// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "UI/Common/PDUserWidget.h"
#include "PDStashPageTabsWidget.generated.h"

class UButton;
class UHorizontalBox;
class UPDInputKeyWidget;
class UPDInventoryComponent;

DECLARE_MULTICAST_DELEGATE_OneParam(FPDStashPageChosen, int32 /*Page*/);

/**
 * 창고 탭 줄([1][2][3][4])이다. 창고를 StashPageSize칸씩 나눈 한 쪽이 탭 하나이고, 창고가 커지면 탭이 늘어난다.
 * 인벤토리 화면과 NPC 창이 같이 쓴다. 탭을 누르면 OnPageChosen을 알리고, 그 쪽을 그리는 것은 쓰는 쪽이 한다.
 * 이전·다음 탭 키 안내를 양끝에 둘 수 있다(인벤토리 화면의 Q·E). 탭이 하나뿐이면 줄을 숨긴다.
 */
UCLASS()
class PADO_API UPDStashPageTabsWidget : public UPDUserWidget
{
	GENERATED_BODY()

public:
	/** 창고 칸 수에 맞는 탭 수다(StashPageSize칸씩 올림, 최소 1). */
	static int32 GetPageCount(const UPDInventoryComponent& Inventory);

	/** 탭 하나가 그리는 창고 칸 범위다. 범위 밖 탭은 가까운 끝 탭으로 맞춘다. */
	static void GetPageRange(const UPDInventoryComponent& Inventory, int32 Page, int32& OutFirstSlot, int32& OutCount);

	/** 이전·다음 탭 키 안내를 양끝에 보인다. */
	void SetKeyHints(const FKey& PreviousKey, const FKey& NextKey);

	/** 탭 수와 고른 탭을 맞춘다. 탭 수가 같으면 버튼을 다시 만들지 않는다. */
	void SetPages(int32 PageCount, int32 SelectedPage);

	/** 끄면 탭을 누를 수 없고 고른 탭 표시도 없다(창고 검색 중에는 모든 탭에서 찾는다). */
	void SetTabsEnabled(bool bEnabled);

	int32 GetPageCountShown() const { return PageCount; }
	int32 GetSelectedPage() const { return SelectedPage; }
	bool AreTabsEnabled() const { return bTabsEnabled; }

	FPDStashPageChosen OnPageChosen;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	UFUNCTION()
	void HandleTabClicked();

	/** 저장해 둔 탭 수·고른 탭·키 안내를 위젯에 반영한다. 아직 만들기 전이면 만들 때 반영한다. */
	void Apply();

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> TabRow;

	UPROPERTY(Transient)
	TObjectPtr<UPDInputKeyWidget> PreviousHint;

	UPROPERTY(Transient)
	TObjectPtr<UPDInputKeyWidget> NextHint;

	/** 버튼 순서가 곧 탭 번호다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> Tabs;

	FKey PreviousKey;
	FKey NextKey;
	int32 PageCount = 1;
	int32 SelectedPage = 0;
	bool bTabsEnabled = true;
};
