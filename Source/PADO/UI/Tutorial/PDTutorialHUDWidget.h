#pragma once

#include "CoreMinimal.h"
#include "UI/Common/PDUserWidget.h"
#include "Tutorial/Struct/PDTutorialLine.h"
#include "PDTutorialHUDWidget.generated.h"

class UAudioComponent;
class UBorder;
class UPanelWidget;
class UPDTutorialKeyPromptEntry;
class UTextBlock;
class ULocalPlayer;
class UPDMapStyle;
class USoundBase;

/**
 * 튜토리얼 무전 자막과 키 안내를 보여 주는 HUD다. 배치와 모양은 WBP(WBP_TutorialHUD)가 정하고, 여기서는 순서와 시간만 관리한다.
 * 자막은 UPDGameUserSettings의 자막 켜기·크기·배경 설정을 따른다. 메뉴 창이 열려 있으면 잠시 숨긴다.
 * WBP 레이아웃이 없으면(이 클래스를 그대로 쓰면) PDUITheme 글꼴로 최소 레이아웃을 만들어 대신 쓴다.
 */
UCLASS(Blueprintable)
class PADO_API UPDTutorialHUDWidget : public UPDUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * 대사를 차례로 재생한다. 재생 중이면 뒤에 붙인다.
	 * 다만 아직 끝나지 않은 행동 단계(Timed가 아닌 줄, 예: 치료 T08~T08d)는 접고 새 대사를 바로 띄운다.
	 * 플레이어가 그 행동을 하지 않고 다음 구역으로 가면 뒤 안내와 목표 마커가 단계 시간이 끝날 때까지 밀리지 않게 한다.
	 */
	void EnqueueLines(const TArray<FPDTutorialLine>& Lines);

	/**
	 * 지금 줄과 기다리는 줄에서 Timed가 아닌 행동 단계를 뺀다. 시간으로 넘어가는 줄은 그대로 둔다.
	 * 지금 줄을 뺐으면 true다. EnqueueLines가 새 대사를 받기 전에 부른다(테스트에서 직접 확인한다).
	 */
	static bool DropUnfinishedSteps(TOptional<FPDTutorialLine>& InOutCurrent, TArray<FPDTutorialLine>& InOutQueue);

	/**
	 * 자막·키 안내를 가릴지다. 가방 같은 플레이 중 창은 가리지 않고, ESC·설정 같은 전체 메뉴(UPDUISubsystem::IsFullMenuOpen)만 가린다.
	 * 지금 줄이 창 위에 띄우는 줄이면 전체 메뉴가 열려 있어도 보인다.
	 */
	static bool ShouldHideForWindows(bool bFullMenuOpen, bool bLineShowsOverWindows) { return bFullMenuOpen && !bLineShowsOverWindows; }

	/** 아직 도착하지 않은 것으로 되돌린다. 다시 안내하는 트리거가 같은 목표(시체 등)를 다시 가리킬 때 쓴다. */
	void ForgetReachedObjective(FName Tag) { ReachedObjectiveTags.Remove(Tag); }

	/** 무전이 끊긴다: 재생 중인 음성을 멈추고, 지금 줄·기다리는 줄·자막·키 안내를 모두 내린다. 목표 마커는 그대로 둔다. */
	void CutRadio();

	/** 남은 대사와 키 안내를 모두 지우고 음성을 멈춘다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Tutorial")
	void ClearAll();

	bool IsIdle() const { return !Current.IsSet() && Queue.IsEmpty(); }

	/** 동작에 매핑된 키보드·마우스 키를 찾는다. 없으면 FallbackKeys를 쓴다. */
	static TArray<FKey> ResolvePromptKeys(const ULocalPlayer* Player, const FPDTutorialKeyPrompt& Prompt);

	/** 자막을 보여 줄 시간이다. 음성 길이가 있으면 음성 길이에 여유를 더하고, 없으면 Duration을 쓴다. */
	static float ResolveLineSeconds(const FPDTutorialLine& Line, float VoiceSeconds);

	/** 자막 크기 설정을 패널 배율로 바꾼다. */
	static float SubtitleScale(uint8 SubtitleSize);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	/** 자막 상자다. 자막이 없으면 숨기고, Border면 자막 배경 설정에 따라 배경 알파를 켜고 끈다. */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> SubtitlePanel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SpeakerText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SubtitleText;
	/** 키 안내 줄(KeyPromptEntryClass)이 들어가는 패널이다. */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> KeyPromptBox;

	/** 키 안내 한 줄 위젯이다(WBP_TutorialKeyPrompt). 비우면 C++ 기본 모양을 쓴다. */
	UPROPERTY(EditAnywhere, Category = "Tutorial")
	TSubclassOf<UPDTutorialKeyPromptEntry> KeyPromptEntryClass;

	/** 화면 목표 마커 모양이다. 지도 스타일의 목표(동굴 장약) 마커를 그대로 쓴다. */
	UPROPERTY(EditAnywhere, Category = "Tutorial|Objective")
	TSoftObjectPtr<UPDMapStyle> ObjectiveMarkerStyle = TSoftObjectPtr<UPDMapStyle>(FSoftObjectPath(TEXT("/Game/PADO/UI/Map/Styles/DA_MapStyle_Default.DA_MapStyle_Default")));

	/** 목표 마커·화면 밖 화살표 색이다(시안 강조 주황). */
	UPROPERTY(EditAnywhere, Category = "Tutorial|Objective")
	FLinearColor ObjectiveColor = FLinearColor(.96f, .73f, .35f, 1.f);

	/** 화면 가장자리에서 띄울 여백이다. */
	UPROPERTY(EditAnywhere, Category = "Tutorial|Objective", meta = (ClampMin = "0"))
	float ObjectiveEdgeMargin = 70.f;

	/**
	 * 무전 음성 볼륨 배율이다. 음성은 지금처럼 효과음(SCL_Effects)·마스터 음량 설정을 따르고, 그 위에 이 배율을 곱한다.
	 * 원본 WAV는 최대 -1.4dBFS로 정규화되어 있어 2.0(+6dB)이면 큰 소리와 겹칠 때 출력 단계에서 깎일 수 있다.
	 */
	UPROPERTY(EditAnywhere, Category = "Tutorial", meta = (ClampMin = "0", UIMax = "4"))
	float VoiceVolumeMultiplier = 2.0f;


	/** 대사 사이 기본 여유(초)다. 음성 끝과 다음 줄 사이에 더한다. */
	UPROPERTY(EditAnywhere, Category = "Tutorial", meta = (ClampMin = "0")) float LineGapSeconds = 0.35f;

private:
	struct FPromptView
	{
		TWeakObjectPtr<UPDTutorialKeyPromptEntry> Entry;
		TArray<FKey> Keys;
		TArray<bool> Checked;
		EPDTutorialKeyCompletion Completion = EPDTutorialKeyCompletion::AllKeys;
		bool bCompleteWhenWindowOpens = false;
		/** 안내가 뜰 때 이미 누르고 있던 키다. 한 번 뗐다가 다시 눌러야 확인으로 친다. */
		TSet<FKey> HeldAtStart;
		/** 아무 키도 누르지 않을 때 저절로 내리는 시간이다. */
		float Remaining = 0.f;
		/** 끝난 뒤 지난 시간이다. 음수면 아직 끝나지 않았다. */
		float SinceComplete = -1.f;
		/** 사라진 뒤에도 자리를 지킨다. 남은 안내가 움직이지 않게 묶음이 모두 끝날 때 함께 뗀다. */
		bool bFinished = false;
	};

	/** 시안 값: 다 누른 뒤 유지 1.15초, 사라지는 0.32초. */
	UPROPERTY(EditAnywhere, Category = "Tutorial", meta = (ClampMin = "0")) float PromptCompleteHoldSeconds = 1.15f;
	UPROPERTY(EditAnywhere, Category = "Tutorial", meta = (ClampMin = "0.01")) float PromptFadeSeconds = 0.32f;

	/** WBP 레이아웃이 없을 때 자막·키 안내 최소 레이아웃을 만든다. */
	void BuildDefaultLayout();
	void StartNextLine();
	void ShowPrompts(const FPDTutorialLine& Line);
	void ClearPrompts();
	void RefreshSubtitleSettings();
	void SetSubtitleVisible(bool bVisible);
	/** Timed가 아닌 줄의 넘어갈 조건을 본다. */
	bool IsStepSatisfied(const FPDTutorialLine& Line) const;
	int32 CountItem(FGameplayTag ItemId) const;
	class UPDInventoryComponent* FindInventory() const;
	/** 아이템이 든 퀵슬롯 키다. 없으면 무효 키다. */
	FKey FindItemQuickslotKey(FGameplayTag ItemId) const;
	FText FormatSubtitle(const FPDTutorialLine& Line) const;
	void SetObjective(const FPDTutorialLine& Line);
	void SetObjective(FName Tag, const FText& Label, float ArrivalRadius, FName NextTag, const FText& NextLabel);
	void TickObjective(float DeltaSeconds);

	TArray<FPDTutorialLine> Queue;
	TOptional<FPDTutorialLine> Current;
	/** 현재 줄의 자막이 남은 시간이다. 0 이하가 되면 다음 줄 대기로 넘어간다. */
	float LineRemaining = 0.f;
	/** 다음 줄을 시작하기 전 대기 시간이다. */
	float GapRemaining = 0.f;
	TArray<FPromptView> Prompts;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> VoiceComponent;
	bool bHiddenForWindow = false;
	TOptional<float> SubtitleBackgroundAlpha;

	/** 지금 줄이 시작될 때의 아이템 수(ItemUsed 판정용)와 경과 시간이다. */
	int32 StepStartItemCount = 0;
	float StepElapsed = 0.f;
	bool bLastWindowOpen = false;

	TWeakObjectPtr<AActor> ObjectiveTarget;
	FText ObjectiveLabel;
	FName ObjectiveNextTag;
	FText ObjectiveNextLabel;
	FName ObjectiveDoneLine;
	/** 지금 가리키는 목표 태그다. */
	FName ActiveObjectiveTag;
	/** 이미 도착(완료)한 목표 태그들이다. 같은 목적지를 다른 줄이 다시 띄우지 않게 한다. */
	TSet<FName> ReachedObjectiveTags;
	/** 같은 태그의 액터가 여럿인 목표(코어 줍기)다. 하나를 주울 때마다 남은 것 중 가장 가까운 것으로 옮긴다. */
	FName ObjectiveGroupTag;
	int32 ObjectiveGroupTotal = 0;
	int32 ObjectiveGroupRemaining = 0;
	/** 목표 묶음에서 아직 남은(줍지 않은) 액터 중 가장 가까운 것을 고른다. */
	AActor* FindNearestRemaining(FName Tag, int32& OutRemaining) const;
	static bool IsObjectiveCollected(const AActor* Actor);
	/** 목표를 끝낸다. 도착 표시·소리를 내고 ObjectiveDoneLine 대사를 띄운다. */
	void CompleteObjective();
	/** 묶음의 마지막으로 가리킨 액터다. 다 주운 뒤 도착 표시를 그 자리에 잠깐 보인다. */
	TWeakObjectPtr<AActor> LastGroupTarget;
	float ObjectiveArrivalRadius = 300.f;
	/** 도착 뒤 지난 시간이다. 음수면 진행 중이다. */
	float ObjectiveSinceArrival = -1.f;
	/** 그릴 위치(위젯 좌표)와 화면 밖이면 가리키는 방향이다. */
	FVector2D ObjectiveDrawPosition = FVector2D::ZeroVector;
	TOptional<FVector2D> ObjectiveOffscreenDirection;
	FText ObjectiveDrawText;
	bool bObjectiveVisible = false;
};
