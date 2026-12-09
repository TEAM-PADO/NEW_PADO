#include "UI/Tutorial/PDTutorialHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/AudioComponent.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Kismet/GameplayStatics.h"
#include "Settings/PDGameUserSettings.h"
#include "Sound/SoundBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUILog.h"
#include "UI/PDUISubsystem.h"
#include "UI/Tutorial/PDTutorialKeyPromptEntry.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Interaction/Door/PDDoorActor.h"
#include "Tutorial/PDBreakableActor.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "Item/PDWorldItemActor.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDItemContainer.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Map/PDMapMarkerDrawing.h"
#include "UI/Map/PDMapStyle.h"
#include "UI/PDUISettings.h"

TArray<FKey> UPDTutorialHUDWidget::ResolvePromptKeys(const ULocalPlayer* Player, const FPDTutorialKeyPrompt& Prompt)
{
	TArray<FKey> Keys;
	const auto* Input = Player ? Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	for (const TSoftObjectPtr<UInputAction>& Soft : Prompt.Actions)
	{
		const UInputAction* Action = Soft.LoadSynchronous();
		if (!Input || !Action) continue;
		for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
		{
			// 패드 키와 마우스 축은 키캡으로 보여 주지 않는다.
			if (Key.IsValid() && !Key.IsGamepadKey() && !Key.IsAxis2D() && !Key.IsAxis1D()) Keys.AddUnique(Key);
		}
	}
	if (Keys.IsEmpty())
	{
		for (const FKey& Key : Prompt.FallbackKeys)
		{
			if (Key.IsValid()) Keys.AddUnique(Key);
		}
	}
	else if (!Prompt.FallbackKeys.IsEmpty())
	{
		// 매핑 순서(W S A D)가 아니라 대사 표의 대체 키 순서(W A S D)로 보여 준다. 재설정한 키는 뒤에 둔다.
		Keys.StableSort([&Prompt](const FKey& A, const FKey& B)
		{
			const int32 IndexA = Prompt.FallbackKeys.Find(A);
			const int32 IndexB = Prompt.FallbackKeys.Find(B);
			return (IndexA == INDEX_NONE ? MAX_int32 : IndexA) < (IndexB == INDEX_NONE ? MAX_int32 : IndexB);
		});
	}
	return Keys;
}

float UPDTutorialHUDWidget::ResolveLineSeconds(const FPDTutorialLine& Line, const float VoiceSeconds)
{
	// 음성 길이를 알 수 없으면(0 또는 무한 반복) 지정 시간을 쓴다.
	return VoiceSeconds > 0.f && VoiceSeconds < INDEFINITELY_LOOPING_DURATION ? VoiceSeconds + 0.4f : FMath::Max(Line.Duration, 0.5f);
}

float UPDTutorialHUDWidget::SubtitleScale(const uint8 SubtitleSize)
{
	switch (static_cast<EPDSubtitleSize>(SubtitleSize))
	{
	case EPDSubtitleSize::Small: return 0.85f;
	case EPDSubtitleSize::Large: return 1.2f;
	default: return 1.f;
	}
}

TSharedRef<SWidget> UPDTutorialHUDWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget) BuildDefaultLayout();
	return Super::RebuildWidget();
}

void UPDTutorialHUDWidget::BuildDefaultLayout()
{
	const UPDUITheme& Theme = *UPDUITheme::Get();
	const auto MakeText = [this, &Theme](const FName Name, const int32 Size, const FLinearColor& Color)
	{
		auto* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		FSlateFontInfo Font = Theme.BodyFont;
		Font.Size = Size;
		Text->SetFont(Font);
		Text->SetColorAndOpacity(FSlateColor(Color));
		Text->SetShadowOffset(FVector2D(1.f, 1.f));
		Text->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f));
		return Text;
	};

	auto* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	// 화면 아래 가운데: 키 안내 줄 → 자막 상자 순서로 쌓는다.
	auto* Bottom = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("BottomStack"));
	if (auto* BottomSlot = Root->AddChildToCanvas(Bottom))
	{
		BottomSlot->SetAnchors(FAnchors(0.5f, 1.f));
		BottomSlot->SetAlignment(FVector2D(0.5f, 1.f));
		BottomSlot->SetPosition(FVector2D(0.f, -110.f));
		BottomSlot->SetAutoSize(true);
	}

	// 키 안내: 시안 위치(왼쪽 30, 아래에서 142) 체력 표시 바로 위. 줄이 늘면 위로 쌓인다.
	auto* PromptPanel = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("KeyPromptBox"));
	if (auto* PromptSlot = Root->AddChildToCanvas(PromptPanel))
	{
		PromptSlot->SetAnchors(FAnchors(0.f, 1.f));
		PromptSlot->SetAlignment(FVector2D(0.f, 1.f));
		PromptSlot->SetPosition(FVector2D(30.f, -142.f + 50.f));
		PromptSlot->SetAutoSize(true);
	}
	KeyPromptBox = PromptPanel;

	auto* Background = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SubtitlePanel"));
	Background->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.55f));
	Background->SetPadding(FMargin(22.f, 10.f));
	Background->SetRenderTransformPivot(FVector2D(0.5f, 1.f));
	if (auto* SubtitleSlot = Bottom->AddChildToVerticalBox(Background)) SubtitleSlot->SetHorizontalAlignment(HAlign_Center);
	SubtitlePanel = Background;

	auto* SubtitleStack = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SubtitleStack"));
	Background->AddChild(SubtitleStack);
	SpeakerText = MakeText(TEXT("SpeakerText"), 15, Theme.Accent);
	if (auto* SpeakerSlot = SubtitleStack->AddChildToVerticalBox(SpeakerText)) SpeakerSlot->SetHorizontalAlignment(HAlign_Center);
	SubtitleText = MakeText(TEXT("SubtitleText"), 22, Theme.Foreground);
	SubtitleText->SetJustification(ETextJustify::Center);
	SubtitleText->SetAutoWrapText(true);
	SubtitleText->SetWrapTextAt(1050.f);
	if (auto* LineSlot = SubtitleStack->AddChildToVerticalBox(SubtitleText)) LineSlot->SetHorizontalAlignment(HAlign_Center);
}

void UPDTutorialHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 레이드 HUD 안에 들어 있어도 튜토리얼 대사가 오기 전에는 접혀 있다. 레이드 화면은 그대로다.
	SetVisibility(ESlateVisibility::Collapsed);
	SetSubtitleVisible(false);
	RefreshSubtitleSettings();
}

void UPDTutorialHUDWidget::NativeDestruct()
{
	ClearAll();
	Super::NativeDestruct();
}

bool UPDTutorialHUDWidget::DropUnfinishedSteps(TOptional<FPDTutorialLine>& InOutCurrent, TArray<FPDTutorialLine>& InOutQueue)
{
	InOutQueue.RemoveAll([](const FPDTutorialLine& Line) { return Line.Advance != EPDTutorialLineAdvance::Timed; });
	if (!InOutCurrent.IsSet() || InOutCurrent->Advance == EPDTutorialLineAdvance::Timed) return false;
	InOutCurrent.Reset();
	return true;
}

void UPDTutorialHUDWidget::EnqueueLines(const TArray<FPDTutorialLine>& Lines)
{
	if (!Lines.IsEmpty())
	{
		// 다음 구역에 들어섰는데 앞 행동 단계(치료 등)가 남아 있으면 접는다. 남은 키 안내와 자막도 내린다.
		const FName DroppedId = Current.IsSet() ? Current->Id : NAME_None;
		const int32 QueuedBefore = Queue.Num();
		if (DropUnfinishedSteps(Current, Queue))
		{
			ClearPrompts();
			SetSubtitleVisible(false);
			GapRemaining = 0.f;
			UE_LOG(LogPDUI, Log, TEXT("PD.Tutorial: step %s dropped for new lines (%d queued steps dropped)."),
				*DroppedId.ToString(), QueuedBefore - Queue.Num());
		}
		else if (Queue.Num() != QueuedBefore)
		{
			UE_LOG(LogPDUI, Log, TEXT("PD.Tutorial: %d queued steps dropped for new lines."), QueuedBefore - Queue.Num());
		}
	}

	const bool bWasIdle = IsIdle();
	if (!Lines.IsEmpty()) SetVisibility(ESlateVisibility::HitTestInvisible);
	Queue.Append(Lines);
	if (bWasIdle && !Queue.IsEmpty())
	{
		GapRemaining = Queue[0].Delay;
		if (GapRemaining <= 0.f) StartNextLine();
	}
}

void UPDTutorialHUDWidget::ClearAll()
{
	Queue.Reset();
	Current.Reset();
	LineRemaining = GapRemaining = 0.f;
	if (VoiceComponent)
	{
		VoiceComponent->Stop();
		VoiceComponent = nullptr;
	}
	ClearPrompts();
	SetSubtitleVisible(false);
}

void UPDTutorialHUDWidget::CutRadio()
{
	if (VoiceComponent) VoiceComponent->Stop();
	VoiceComponent = nullptr;
	Queue.Reset();
	Current.Reset();
	ClearPrompts();
	SetSubtitleVisible(false);
	UE_LOG(LogPDUI, Log, TEXT("PD.Tutorial: radio cut."));
}

void UPDTutorialHUDWidget::ClearPrompts()
{
	for (const FPromptView& View : Prompts)
	{
		if (UPDTutorialKeyPromptEntry* Entry = View.Entry.Get()) Entry->RemoveFromParent();
	}
	Prompts.Reset();
}

void UPDTutorialHUDWidget::StartNextLine()
{
	if (Queue.IsEmpty()) return;
	Current = Queue[0];
	Queue.RemoveAt(0);
	const FPDTutorialLine& Line = Current.GetValue();
	if (!Line.ObjectiveTag.IsNone()) SetObjective(Line);

	// 이미 해 둔 단계(예: 붕대가 줍자마자 퀵슬롯에 들어간 경우)는 안내를 띄우지 않고 넘어간다.
	if (Line.Advance != EPDTutorialLineAdvance::Timed && Line.Advance != EPDTutorialLineAdvance::ItemUsed && IsStepSatisfied(Line))
	{
		UE_LOG(LogPDUI, Log, TEXT("PD.Tutorial: line %s already satisfied, skipped."), *Line.Id.ToString());
		Current.Reset();
		GapRemaining = 0.f;
		return;
	}

	float VoiceSeconds = 0.f;
	// 음성이 없는 줄(가방 단계 같은 키 안내)이 이어지면 앞 줄 음성은 끝까지 둔다. 새 음성이 있을 때만 앞 음성을 멈춘다.
	if (USoundBase* Voice = Line.Voice.LoadSynchronous())
	{
		if (VoiceComponent) VoiceComponent->Stop();
		VoiceComponent = nullptr;
		VoiceSeconds = Voice->GetDuration();
		VoiceComponent = UGameplayStatics::SpawnSound2D(this, Voice, VoiceVolumeMultiplier);
	}
	LineRemaining = ResolveLineSeconds(Line, VoiceSeconds);

	StepElapsed = 0.f;
	StepStartItemCount = Line.AdvanceItem.IsValid() ? CountItem(Line.AdvanceItem) : 0;
	if (SubtitleText) SubtitleText->SetText(FormatSubtitle(Line));
	if (SpeakerText)
	{
		SpeakerText->SetText(Line.Speaker);
		SpeakerText->SetVisibility(Line.Speaker.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	RefreshSubtitleSettings();
	SetSubtitleVisible(!Line.Subtitle.IsEmpty());
	ShowPrompts(Line);
	UE_LOG(LogPDUI, Log, TEXT("PD.Tutorial: line %s (%.1fs, voice=%s)"), *Line.Id.ToString(), LineRemaining, VoiceSeconds > 0.f ? TEXT("yes") : TEXT("no"));
}

void UPDTutorialHUDWidget::ShowPrompts(const FPDTutorialLine& Line)
{
	if (Line.Prompts.IsEmpty() || !KeyPromptBox) return;
	// 새 안내가 오면 지난 안내는 내린다. 한 화면에 한 단계의 키만 보이게 한다.
	ClearPrompts();

	const TSubclassOf<UPDTutorialKeyPromptEntry> EntryClass = KeyPromptEntryClass ? KeyPromptEntryClass : TSubclassOf<UPDTutorialKeyPromptEntry>(UPDTutorialKeyPromptEntry::StaticClass());
	APlayerController* Controller = GetOwningPlayer();
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	for (const FPDTutorialKeyPrompt& Prompt : Line.Prompts)
	{
		TArray<FKey> Keys = ResolvePromptKeys(Player, Prompt);
		if (Prompt.bUseItemQuickslotKey)
		{
			// 실제로 아이템을 넣은 퀵슬롯 키를 보여 준다. 아직 없으면 원래 키를 둔다.
			const FKey SlotKey = FindItemQuickslotKey(Line.AdvanceItem);
			if (SlotKey.IsValid()) Keys = { SlotKey };
		}
		if (Keys.IsEmpty()) continue;
		auto* Entry = Controller ? CreateWidget<UPDTutorialKeyPromptEntry>(Controller, EntryClass) : CreateWidget<UPDTutorialKeyPromptEntry>(this, EntryClass);
		if (!Entry) continue;
		KeyPromptBox->AddChild(Entry);
		Entry->SetPrompt(Keys, Prompt.Label);
		Entry->SetVisibility(ESlateVisibility::HitTestInvisible);

		FPromptView View;
		View.Entry = Entry;
		View.Remaining = Line.PromptTimeout;
		View.Completion = Prompt.Completion;
		View.bCompleteWhenWindowOpens = Prompt.bCompleteWhenWindowOpens;
		View.Checked.Init(false, Keys.Num());
		if (Controller)
		{
			for (const FKey& Key : Keys)
			{
				if (Controller->IsInputKeyDown(Key)) View.HeldAtStart.Add(Key);
			}
		}
		View.Keys = MoveTemp(Keys);
		Prompts.Add(MoveTemp(View));
	}
}

void UPDTutorialHUDWidget::NativeTick(const FGeometry& Geometry, const float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);

	// 가방(시체 뒤지기 포함)처럼 플레이 중 여는 창이 열려 있어도 자막과 키 안내를 그대로 보여 준다. 창을 보는 사이에 대사를 놓치지 않게 한다.
	// ESC·설정 같은 전체 메뉴가 열려 있을 때만 가린다(시간은 계속 흐른다). 창 위에 띄우는 줄(가방 단계)은 그때도 보인다.
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const bool bWindow = UI && UI->IsWindowOpen();
	const bool bWindowOpened = bWindow && !bLastWindowOpen;
	bLastWindowOpen = bWindow;
	const bool bHide = ShouldHideForWindows(UI && UI->IsFullMenuOpen(), Current.IsSet() && Current->bShowOverWindows);
	if (bHide != bHiddenForWindow)
	{
		bHiddenForWindow = bHide;
		SetRenderOpacity(bHide ? 0.f : 1.f);
	}

	if (Current.IsSet())
	{
		LineRemaining -= DeltaSeconds;
		StepElapsed += DeltaSeconds;
		const bool bStep = Current->Advance != EPDTutorialLineAdvance::Timed;
		const bool bSatisfied = bStep && IsStepSatisfied(*Current);
		const bool bLineDone = bStep ? (bSatisfied || StepElapsed >= Current->AdvanceTimeout) : LineRemaining <= 0.f;
		if (bStep && SubtitleText) SubtitleText->SetText(FormatSubtitle(*Current));
		if (bLineDone)
		{
			if (bSatisfied)
			{
				// 단계를 해냈으면 남은 키 안내를 확인 표시로 바꾼 뒤 평소처럼 잠깐 두고 사라지게 한다.
				for (FPromptView& View : Prompts)
				{
					if (View.SinceComplete >= 0.f || !View.Entry.IsValid()) continue;
					for (int32 KeyIndex = 0; KeyIndex < View.Keys.Num(); ++KeyIndex) View.Entry->SetKeyState(KeyIndex, false, true);
					View.SinceComplete = 0.f;
				}
			}
			else if (bStep) ClearPrompts();
			Current.Reset();
			SetSubtitleVisible(false);
			GapRemaining = Queue.IsEmpty() ? 0.f : LineGapSeconds + Queue[0].Delay;
		}
	}
	else if (!Queue.IsEmpty())
	{
		GapRemaining -= DeltaSeconds;
		if (GapRemaining <= 0.f) StartNextLine();
	}

	const APlayerController* Controller = GetOwningPlayer();
	for (int32 Index = Prompts.Num() - 1; Index >= 0; --Index)
	{
		FPromptView& View = Prompts[Index];
		UPDTutorialKeyPromptEntry* Entry = View.Entry.Get();
		if (!Entry)
		{
			Prompts.RemoveAt(Index);
			continue;
		}
		if (View.bFinished) continue;
		if (View.SinceComplete < 0.f)
		{
			View.Remaining -= DeltaSeconds;
			int32 CheckedCount = 0;
			for (int32 KeyIndex = 0; KeyIndex < View.Keys.Num(); ++KeyIndex)
			{
				const FKey& Key = View.Keys[KeyIndex];
				const bool bDown = Controller && !bWindow && Controller->IsInputKeyDown(Key);
				if (!bDown) View.HeldAtStart.Remove(Key);
				// 안내가 뜰 때 누르고 있던 키는 한 번 뗐다가 다시 눌러야 확인으로 친다.
				const bool bFresh = bDown && !View.HeldAtStart.Contains(Key);
				if (bFresh) View.Checked[KeyIndex] = true;
				Entry->SetKeyState(KeyIndex, bFresh, View.Checked[KeyIndex]);
				CheckedCount += View.Checked[KeyIndex] ? 1 : 0;
			}
			bool bDone = View.Completion == EPDTutorialKeyCompletion::AnyKey ? CheckedCount > 0
				: CheckedCount == View.Keys.Num();
			// E로 시체 열기·Tab처럼 창이 입력을 가져가 키가 안 잡히는 안내는 창이 열리면 끝낸다.
			if (View.bCompleteWhenWindowOpens && bWindowOpened)
			{
				bDone = true;
				for (int32 KeyIndex = 0; KeyIndex < View.Keys.Num(); ++KeyIndex) Entry->SetKeyState(KeyIndex, false, true);
			}
			if (bDone)
			{
				View.SinceComplete = 0.f;
			}
			else if (View.Remaining <= 0.f)
			{
				// 누르지 않아도 오래 남기지 않는다. 유지 없이 바로 사라진다.
				View.SinceComplete = PromptCompleteHoldSeconds;
			}
			continue;
		}
		View.SinceComplete += DeltaSeconds;
		const float Fade = (View.SinceComplete - PromptCompleteHoldSeconds) / PromptFadeSeconds;
		if (Fade >= 1.f)
		{
			// 바로 떼면 남은 안내가 아래로 밀려 다시 그려진다. 자리는 두고 숨겼다가 묶음이 모두 끝나면 뗀다.
			Entry->SetRenderOpacity(0.f);
			Entry->SetVisibility(ESlateVisibility::Hidden);
			View.bFinished = true;
		}
		else if (Fade > 0.f)
		{
			Entry->SetRenderOpacity(1.f - Fade);
		}
	}

	if (!Prompts.IsEmpty() && !Prompts.ContainsByPredicate([](const FPromptView& View) { return !View.bFinished; }))
	{
		ClearPrompts();
	}

	TickObjective(DeltaSeconds);
}

void UPDTutorialHUDWidget::RefreshSubtitleSettings()
{
	const UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
	if (SubtitlePanel)
	{
		const float Scale = Settings ? SubtitleScale(static_cast<uint8>(Settings->GetSubtitleSize())) : 1.f;
		SubtitlePanel->SetRenderScale(FVector2D(Scale));
	}
	if (auto* Background = Cast<UBorder>(SubtitlePanel))
	{
		const bool bBackground = !Settings || Settings->IsSubtitleBackgroundEnabled();
		FLinearColor Color = Background->GetBrushColor();
		// 배경 색은 WBP에서 정한 값을 기억해 두고 켜고 끌 때 알파만 바꾼다.
		if (!SubtitleBackgroundAlpha.IsSet()) SubtitleBackgroundAlpha = Color.A;
		Color.A = bBackground ? SubtitleBackgroundAlpha.GetValue() : 0.f;
		Background->SetBrushColor(Color);
	}
}

void UPDTutorialHUDWidget::SetSubtitleVisible(const bool bVisible)
{
	if (!SubtitlePanel) return;
	// 자막을 끈 플레이어는 음성만 듣는다. 키 안내는 자막 설정과 상관없이 보여 준다.
	const UPDGameUserSettings* Settings = UPDGameUserSettings::Get();
	const bool bEnabled = !Settings || Settings->AreSubtitlesEnabled();
	SubtitlePanel->SetVisibility(bVisible && bEnabled ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

UPDInventoryComponent* UPDTutorialHUDWidget::FindInventory() const
{
	const APlayerController* Controller = GetOwningPlayer();
	return Controller ? UPDInventoryComponent::FindForPawn(Controller->GetPawn()) : nullptr;
}

int32 UPDTutorialHUDWidget::CountItem(const FGameplayTag ItemId) const
{
	const UPDInventoryComponent* Inventory = FindInventory();
	if (!Inventory || !ItemId.IsValid()) return 0;
	int32 Count = 0;
	const auto Add = [&Count, &ItemId](const TArray<FPDItemContainerEntry>& Entries)
	{
		for (const FPDItemContainerEntry& Entry : Entries)
		{
			if (Entry.Item.ItemId == ItemId) Count += Entry.Item.Quantity;
		}
	};
	Add(Inventory->GetEntries());
	Add(Inventory->GetSafePocketEntries());
	return Count;
}

FKey UPDTutorialHUDWidget::FindItemQuickslotKey(const FGameplayTag ItemId) const
{
	const UPDInventoryComponent* Inventory = FindInventory();
	const int32 QuickslotIndex = Inventory && ItemId.IsValid() ? Inventory->FindQuickslotFor(ItemId) : INDEX_NONE;
	if (QuickslotIndex == INDEX_NONE) return FKey();
	// 퀵슬롯 입력(재지정 키 포함)에서 키를 찾는다. 없으면 기본 배치 3~6이다.
	const TArray<TSoftObjectPtr<UInputAction>>& Actions = GetDefault<UPDUISettings>()->QuickslotActions;
	FPDTutorialKeyPrompt Prompt;
	if (Actions.IsValidIndex(QuickslotIndex)) Prompt.Actions.Add(Actions[QuickslotIndex]);
	else Prompt.Actions.Add(TSoftObjectPtr<UInputAction>(FSoftObjectPath(FString::Printf(TEXT("/Game/PADO/Player/Input/IA_Quickslot%d.IA_Quickslot%d"), QuickslotIndex + 1, QuickslotIndex + 1))));
	const FKey Defaults[] = { EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six };
	if (QuickslotIndex < UE_ARRAY_COUNT(Defaults)) Prompt.FallbackKeys.Add(Defaults[QuickslotIndex]);
	const TArray<FKey> Keys = ResolvePromptKeys(GetOwningLocalPlayer(), Prompt);
	return Keys.IsEmpty() ? FKey() : Keys[0];
}

FText UPDTutorialHUDWidget::FormatSubtitle(const FPDTutorialLine& Line) const
{
	const FString Source = Line.Subtitle.ToString();
	if (!Source.Contains(TEXT("{Slot}"))) return Line.Subtitle;
	// 아이템을 넣은 퀵슬롯 키로 바꾼다. 아직 넣지 않았으면 기본 안내 키(3)를 쓴다.
	const FKey Key = FindItemQuickslotKey(Line.AdvanceItem);
	FFormatNamedArguments Args;
	Args.Add(TEXT("Slot"), Key.IsValid() ? PDInputKey::KeyLabel(Key) : FText::FromString(TEXT("3")));
	return FText::Format(FTextFormat::FromString(Source), Args);
}

bool UPDTutorialHUDWidget::IsStepSatisfied(const FPDTutorialLine& Line) const
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const bool bWindow = UI && UI->IsWindowOpen();
	switch (Line.Advance)
	{
	case EPDTutorialLineAdvance::WindowOpened: return bWindow;
	case EPDTutorialLineAdvance::WindowClosed: return !bWindow;
	case EPDTutorialLineAdvance::QuickslotAssigned:
	{
		const UPDInventoryComponent* Inventory = FindInventory();
		return Inventory && Line.AdvanceItem.IsValid() && Inventory->FindQuickslotFor(Line.AdvanceItem) != INDEX_NONE;
	}
	case EPDTutorialLineAdvance::ItemUsed: return CountItem(Line.AdvanceItem) < StepStartItemCount;
	default: return true;
	}
}

void UPDTutorialHUDWidget::SetObjective(const FPDTutorialLine& Line)
{
	// 같은 목적지(최종 목표)를 가리키는 줄이 여럿이면(T10a·T10b → 쪽문) 먼저 뜬 줄의 마커를 그대로 둔다.
	// 이미 도착한 목적지도 다시 띄우지 않는다.
	const FName Destination = Line.ObjectiveNextTag.IsNone() ? Line.ObjectiveTag : Line.ObjectiveNextTag;
	const FName ActiveDestination = ObjectiveNextTag.IsNone() ? ActiveObjectiveTag : ObjectiveNextTag;
	if (ReachedObjectiveTags.Contains(Destination)
		|| (ObjectiveTarget.IsValid() && ObjectiveSinceArrival < 0.f && ActiveDestination == Destination))
	{
		return;
	}
	SetObjective(Line.ObjectiveTag, Line.ObjectiveLabel, Line.ObjectiveArrivalRadius, Line.ObjectiveNextTag, Line.ObjectiveNextLabel);
	ObjectiveDoneLine = Line.ObjectiveDoneLine;
}

bool UPDTutorialHUDWidget::IsObjectiveCollected(const AActor* Actor)
{
	if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->IsHidden()) return true;
	const auto* Item = Cast<APDWorldItemActor>(Actor);
	return Item && !Item->CanBePickedUp();
}

void UPDTutorialHUDWidget::CompleteObjective()
{
	// 도착 표시를 잠깐 보여 주고 사라진다(효과음 없음). 이어질 대사가 있으면 띄운다(그 대사가 다음 목표를 정한다).
	ObjectiveSinceArrival = 0.f;
	ReachedObjectiveTags.Add(ActiveObjectiveTag);
	const FName DoneLine = ObjectiveDoneLine;
	ObjectiveDoneLine = NAME_None;
	if (!DoneLine.IsNone())
	{
		const UDataTable* Table = GetDefault<UPDUISettings>()->TutorialLineTable.LoadSynchronous();
		const TArray<FPDTutorialLine> Lines = UPDTutorialSubsystem::ResolveLines({ DoneLine }, Table);
		if (!Lines.IsEmpty()) EnqueueLines(Lines);
	}
}

AActor* UPDTutorialHUDWidget::FindNearestRemaining(const FName Tag, int32& OutRemaining) const
{
	OutRemaining = 0;
	TArray<AActor*> Found;
	UGameplayStatics::GetAllActorsWithTag(this, Tag, Found);
	const APawn* Pawn = GetOwningPlayerPawn();
	const FVector From = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;
	// 순서 태그(<묶음 태그>_<번호>, 예: Tut_Core_1)가 있으면 번호가 작은 것부터, 없으면 가까운 것부터 가리킨다.
	const FString Prefix = Tag.ToString() + TEXT("_");
	const auto OrderOf = [&Prefix](const AActor& Actor)
	{
		for (const FName& ActorTag : Actor.Tags)
		{
			const FString Text = ActorTag.ToString();
			if (Text.StartsWith(Prefix) && Text.RightChop(Prefix.Len()).IsNumeric()) return FCString::Atoi(*Text.RightChop(Prefix.Len()));
		}
		return MAX_int32;
	};
	AActor* Best = nullptr;
	int32 BestOrder = MAX_int32;
	double BestDistance = TNumericLimits<double>::Max();
	for (AActor* Actor : Found)
	{
		if (IsObjectiveCollected(Actor)) continue;
		++OutRemaining;
		const int32 Order = OrderOf(*Actor);
		const double Distance = FVector::DistSquared(From, Actor->GetActorLocation());
		if (Order < BestOrder || (Order == BestOrder && Distance < BestDistance))
		{
			BestOrder = Order;
			BestDistance = Distance;
			Best = Actor;
		}
	}
	return Best;
}

void UPDTutorialHUDWidget::SetObjective(const FName Tag, const FText& Label, const float ArrivalRadius, const FName NextTag, const FText& NextLabel)
{
	TArray<AActor*> Found;
	UGameplayStatics::GetAllActorsWithTag(this, Tag, Found);
	ObjectiveTarget = Found.IsEmpty() ? nullptr : Found[0];
	ActiveObjectiveTag = Tag;
	ObjectiveGroupTag = NAME_None;
	ObjectiveGroupTotal = ObjectiveGroupRemaining = 0;
	ObjectiveDoneLine = NAME_None;
	if (Found.Num() > 1)
	{
		ObjectiveGroupTag = Tag;
		ObjectiveGroupTotal = Found.Num();
		ObjectiveTarget = FindNearestRemaining(Tag, ObjectiveGroupRemaining);
	}
	ObjectiveLabel = Label;
	ObjectiveArrivalRadius = ArrivalRadius;
	ObjectiveNextTag = NextTag;
	ObjectiveNextLabel = NextLabel;
	ObjectiveSinceArrival = -1.f;
	bObjectiveVisible = false;
	if (!ObjectiveTarget.IsValid())
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Tutorial: objective tag '%s' not found."), *Tag.ToString());
	}
}

void UPDTutorialHUDWidget::TickObjective(const float DeltaSeconds)
{
	bObjectiveVisible = false;
	// 묶음 목표는 가리키던 것을 주우면 남은 것 중 가장 가까운 것으로 옮긴다. 다 주우면 끝낸다.
	if (!ObjectiveGroupTag.IsNone() && ObjectiveSinceArrival < 0.f && IsObjectiveCollected(ObjectiveTarget.Get()))
	{
		if (AActor* Previous = ObjectiveTarget.Get()) LastGroupTarget = Previous;
		ObjectiveTarget = FindNearestRemaining(ObjectiveGroupTag, ObjectiveGroupRemaining);
		if (!ObjectiveTarget.IsValid())
		{
			ObjectiveGroupTag = NAME_None;
			ObjectiveTarget = LastGroupTarget;
			CompleteObjective();
			if (!ObjectiveTarget.IsValid()) return;
		}
	}
	const AActor* Target = ObjectiveTarget.Get();
	APlayerController* Controller = GetOwningPlayer();
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Target || !Pawn || !Controller->PlayerCameraManager) return;

	// 문·창문처럼 상호작용 안내가 뜨는 대상은 안내와 같은 자리(충돌 경계 가운데)를 가리킨다. 기준점은 바닥·경첩에 있다.
	FVector TargetLocation = Target->GetActorLocation();
	if (Target->IsA<APDDoorActor>() || Target->IsA<APDBreakableActor>())
	{
		FVector Extent;
		Target->GetActorBounds(true, TargetLocation, Extent);
	}
	const float Distance = FVector::Dist(Pawn->GetActorLocation(), TargetLocation);
	if (ObjectiveSinceArrival < 0.f)
	{
		// 도착하거나, 목표 바로 옆 문이 열리면 끝낸다. 부서지는 목표(창문)는 부서져야 끝난다.
		bool bReached;
		if (!ObjectiveGroupTag.IsNone())
		{
			bReached = false;
		}
		else if (const auto* Breakable = Cast<APDBreakableActor>(Target))
		{
			bReached = Breakable->IsBroken();
		}
		else
		{
			bReached = Distance <= ObjectiveArrivalRadius;
			for (TActorIterator<APDDoorActor> It(GetWorld()); It && !bReached; ++It)
			{
				bReached = It->IsOpen() && FVector::Dist(It->GetActorLocation(), TargetLocation) <= 400.f;
			}
		}
		if (bReached && !ObjectiveNextTag.IsNone())
		{
			// 중간 지점은 도착 표시 없이 바로 다음 목표로 넘긴다.
			ReachedObjectiveTags.Add(ActiveObjectiveTag);
			SetObjective(ObjectiveNextTag, ObjectiveNextLabel, 300.f, NAME_None, FText::GetEmpty());
			return;
		}
		if (bReached)
		{
			CompleteObjective();
		}
	}
	else
	{
		ObjectiveSinceArrival += DeltaSeconds;
		if (ObjectiveSinceArrival >= PromptCompleteHoldSeconds + PromptFadeSeconds)
		{
			ObjectiveTarget = nullptr;
			return;
		}
	}

	const FVector2D Size = GetCachedGeometry().GetLocalSize();
	if (Size.X <= 1.f || Size.Y <= 1.f) return;
	const FVector2D Min(ObjectiveEdgeMargin, ObjectiveEdgeMargin);
	const FVector2D Max = Size - Min;
	FVector2D Position;
	const bool bProjected = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Controller, TargetLocation, Position, true);
	ObjectiveOffscreenDirection.Reset();
	if (!bProjected || Position.X < Min.X || Position.Y < Min.Y || Position.X > Max.X || Position.Y > Max.Y)
	{
		// 화면 밖이면 카메라 기준 방향으로 가장자리에 붙이고 화살표로 가리킨다. 뒤에 있으면 아래쪽 가장자리로 보낸다.
		const FRotator ViewRotation = Controller->PlayerCameraManager->GetCameraRotation();
		const FVector Local = ViewRotation.UnrotateVector(TargetLocation - Controller->PlayerCameraManager->GetCameraLocation());
		FVector2D Direction(Local.Y, -Local.Z);
		if (Local.X < 0.f) Direction = FVector2D(Local.Y, FMath::Abs(Local.Z) + FMath::Abs(Local.X));
		if (!Direction.Normalize()) Direction = FVector2D(0.f, 1.f);
		const FVector2D Center = Size * .5f;
		const FVector2D Half = (Max - Min) * .5f;
		const float Scale = FMath::Min(Half.X / FMath::Max(FMath::Abs(Direction.X), KINDA_SMALL_NUMBER),
			Half.Y / FMath::Max(FMath::Abs(Direction.Y), KINDA_SMALL_NUMBER));
		Position = Center + Direction * Scale;
		ObjectiveOffscreenDirection = Direction;
	}
	ObjectiveDrawPosition = Position;
	FText DistanceText = FText::Format(NSLOCTEXT("PADO.Tutorial", "ObjectiveDistance", "{0}m"), FText::AsNumber(FMath::RoundToInt(Distance / 100.f)));
	ObjectiveDrawText = ObjectiveSinceArrival >= 0.f ? NSLOCTEXT("PADO.Tutorial", "ObjectiveDone", "도착")
		: ObjectiveLabel.IsEmpty() ? DistanceText
		: ObjectiveGroupTotal > 0 ? FText::Format(NSLOCTEXT("PADO.Tutorial", "ObjectiveGroupLabel", "{0} {1}/{2} · {3}"), ObjectiveLabel,
			FText::AsNumber(ObjectiveGroupTotal - ObjectiveGroupRemaining), FText::AsNumber(ObjectiveGroupTotal), DistanceText)
		: FText::Format(NSLOCTEXT("PADO.Tutorial", "ObjectiveLabel", "{0} · {1}"), ObjectiveLabel, DistanceText);
	bObjectiveVisible = true;
}

int32 UPDTutorialHUDWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	// 인벤토리·설정(ESC)·지도 같은 창이 열려 있으면 목표 마커는 그리지 않는다.
	// 자막·키 안내는 bShowOverWindows 줄(가방 단계)이면 창 위에도 그대로 보인다.
	if (!bObjectiveVisible || bLastWindowOpen) return Layer;
	const float Fade = ObjectiveSinceArrival < 0.f ? 1.f
		: 1.f - FMath::Clamp((ObjectiveSinceArrival - PromptCompleteHoldSeconds) / PromptFadeSeconds, 0.f, 1.f);
	FLinearColor Color = ObjectiveSinceArrival >= 0.f ? FLinearColor(.49f, .83f, .66f, 1.f) : ObjectiveColor;
	Color.A *= Fade * InWidgetStyle.GetColorAndOpacityTint().A;
	const FVector2D Center = ObjectiveDrawPosition;
	++Layer;

	// 목표 마커: 지도 스타일의 목표(동굴 충전) 마커를 쓴다. 없으면 마름모를 그린다.
	const UPDMapStyle* Style = ObjectiveMarkerStyle.Get();
	if (!Style) Style = ObjectiveMarkerStyle.LoadSynchronous();
	if (Style && Style->CaveCharge.Brush.DrawAs != ESlateBrushDrawType::NoDrawType)
	{
		PDMapMarkerDrawing::Paint(AllottedGeometry, OutDrawElements, Layer, InWidgetStyle, Style->CaveCharge, Center,
			FText::GetEmpty(), Color, false, 1.f, 0.f, false);
	}
	else
	{
		constexpr float R = 11.f;
		const TArray<FVector2D> Diamond = { Center + FVector2D(0, -R), Center + FVector2D(R, 0), Center + FVector2D(0, R), Center + FVector2D(-R, 0), Center + FVector2D(0, -R) };
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(), Diamond, ESlateDrawEffect::None, Color, true, 2.5f);
	}
	// 화면 밖이면 가리키는 방향으로 화살촉을 붙인다.
	if (ObjectiveOffscreenDirection.IsSet())
	{
		const FVector2D Dir = ObjectiveOffscreenDirection.GetValue();
		const FVector2D Side(-Dir.Y, Dir.X);
		const FVector2D Tip = Center + Dir * 26.f;
		const TArray<FVector2D> Arrow = { Tip - Dir * 10.f + Side * 8.f, Tip, Tip - Dir * 10.f - Side * 8.f };
		FSlateDrawElement::MakeLines(OutDrawElements, Layer + 1, AllottedGeometry.ToPaintGeometry(), Arrow, ESlateDrawEffect::None, Color, true, 3.f);
	}
	// 이름과 거리
	FSlateFontInfo Font = SubtitleText ? SubtitleText->GetFont() : UPDUITheme::Get()->BodyFont;
	Font.Size = 14;
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D TextSize = Measure->Measure(ObjectiveDrawText, Font);
	const FVector2D TextPosition = Center + FVector2D(-TextSize.X * .5f, 18.f);
	FSlateDrawElement::MakeText(OutDrawElements, Layer + 2,
		AllottedGeometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(TextPosition + FVector2D(1, 1))), ObjectiveDrawText, Font,
		ESlateDrawEffect::None, FLinearColor(0, 0, 0, .7f * Color.A));
	FSlateDrawElement::MakeText(OutDrawElements, Layer + 3,
		AllottedGeometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(TextPosition)), ObjectiveDrawText, Font,
		ESlateDrawEffect::None, FLinearColor(.88f, .91f, .90f, Color.A));
	return Layer + 3;
}
