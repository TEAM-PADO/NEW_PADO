#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "PDTutorialKeyPromptEntry.generated.h"

class UPanelWidget;
class UPDInputKeyWidget;
class UTextBlock;

/**
 * 튜토리얼 키 안내 한 줄이다: [라벨] [키캡 키캡 …]. 누른 키는 살짝 눌려 내려가고, 한 번 누른 키 아래에 체크가 붙는다.
 * 시안: Docs/UI/20261124_TutorialMovement(WASD). 모양은 WBP(WBP_TutorialKeyPrompt)가 정한다.
 * KeyTemplate(키 한 칸: 자식 "KeyIcon"(UPDInputKeyWidget)과 "KeyCheck")을 키마다 복제해 KeyBox에 넣는다.
 * WBP 레이아웃이 없으면 시안 값으로 최소 레이아웃을 만든다.
 */
UCLASS(Blueprintable)
class PADO_API UPDTutorialKeyPromptEntry : public UPDUserWidget
{
	GENERATED_BODY()

public:
	void SetPrompt(const TArray<FKey>& Keys, const FText& Label);
	/** 키 하나의 눌림(눌려 내려감)과 확인(체크) 상태를 보여 준다. */
	void SetKeyState(int32 Index, bool bHeld, bool bChecked);
	int32 GetKeyCount() const { return KeyViews.Num(); }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> LabelText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> KeyBox;
	/** 키 한 칸의 원형이다. 보이지 않게 두고 키마다 복제한다. */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> KeyTemplate;

	/** 키 칸의 가로 간격(키 왼쪽 끝 사이 거리)이다. 시안 37. */
	UPROPERTY(EditAnywhere, Category = "Tutorial", meta = (ClampMin = "0")) float KeySpacing = 37.f;
	/** 누르고 있는 키가 내려가는 거리다. 시안 2.5. */
	UPROPERTY(EditAnywhere, Category = "Tutorial") float PressedOffset = 2.5f;

private:
	void BuildDefaultLayout();

	struct FKeyView
	{
		TWeakObjectPtr<UPDInputKeyWidget> Icon;
		TWeakObjectPtr<UWidget> Check;
	};
	TArray<FKeyView> KeyViews;
	UPROPERTY(Transient) TArray<TObjectPtr<UWidget>> KeyColumns;
};
