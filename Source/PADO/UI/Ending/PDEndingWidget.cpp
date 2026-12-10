#include "UI/Ending/PDEndingWidget.h"

#include "Core/Ending/PDEndingSettings.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUILog.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "AudioDevice.h"
#include "GameFramework/InputSettings.h"
#include "UI/Common/PDProgressBar.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "FileMediaSource.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "IMediaTextureSample.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "MediaSampleSink.h"
#include "MediaSoundComponent.h"
#include "MediaSource.h"
#include "MediaTexture.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "PDEnding"

namespace PDEndingWidget
{
	/** 영상이 이 시간 안에 재생을 시작하지 않으면 실패로 보고 크레딧으로 넘어갑니다. */
	constexpr float MovieOpenTimeout = 8.f;
	/** 끝 알림이 오지 않는 경우를 대비한 영상 단계 최대 시간입니다. */
	constexpr float MovieHardLimit = 600.f;
	/** 배속을 지원하지 않는 플레이어에서 탐색 방식 빨리감기를 하는 간격(초)입니다. */
	constexpr float SeekFastForwardInterval = 0.25f;
	/** 빨리감기 중 영상 소리를 끄고 켤 때의 페이드 시간(초)입니다. 뚝 끊기는 소리를 막습니다. */
	constexpr float MovieAudioFadeSeconds = 0.2f;
	/** 1배속 재생 중 재생 시간이 이만큼(초) 멈추면 정지로 보고 다시 재생을 시도합니다. */
	constexpr float StallSeconds = 2.f;
	/** 첫 프레임 정보가 오지 않아도 재생 시작 뒤 이 시간(초)이 지나면 영상 이미지를 보입니다. */
	constexpr float RevealFallbackSeconds = 1.f;
	const FVector2D MovieSize(1920.f, 1080.f);

#if !UE_BUILD_SHIPPING
	/** 개발용: 켜고 엔딩/크레딧 영상을 열면 화면으로 넘어간 영상 프레임 수를 1초마다 로그로 남깁니다. */
	static TAutoConsoleVariable<bool> CVarLogVideoFrames(
		TEXT("PD.Ending.LogVideoFrames"), false,
		TEXT("엔딩·크레딧 영상이 화면으로 넘긴 프레임 수(초당)와 배속을 1초마다 로그로 남깁니다. 영상을 열 때 켜져 있어야 합니다."));
#endif

	FSlateFontInfo MakeFont(const UWidget* Widget, const int32 Size, const FName Typeface)
	{
		const UPDUITheme* Theme = UPDUITheme::Resolve(Widget);
		FSlateFontInfo Font = Theme && Theme->BodyFont.FontObject ? Theme->BodyFont : FCoreStyle::GetDefaultFontStyle(Typeface, Size);
		Font.Size = Size;
		if (Theme && Theme->BodyFont.FontObject && !Typeface.IsNone())
		{
			Font.TypefaceFontName = Typeface;
		}
		return Font;
	}
}

/**
 * 개발 빌드 진단용 영상 샘플 싱크입니다. 플레이어가 화면(텍스처)에 내보내는 영상 샘플을 받는 즉시 세고 버립니다.
 * 샘플을 붙잡지 않으므로 디코더 샘플 풀을 막지 않습니다.
 */
class FPDEndingVideoFrameCounter : public FMediaTextureSampleSink
{
public:
	virtual bool Enqueue(const TSharedRef<IMediaTextureSample, ESPMode::ThreadSafe>& Sample) override
	{
		const int64 Ticks = Sample->GetTime().GetTime().GetTicks();
		Delivered.IncrementExchange();
		if (LastTicks.Exchange(Ticks) != Ticks)
		{
			Distinct.IncrementExchange();
		}
		return true;
	}
	virtual int32 Num() const override { return 0; }
	virtual void RequestFlush() override { FlushCount.IncrementExchange(); }
	virtual uint32 GetFlushCount() const override { return FlushCount.Load(); }

	TAtomic<int32> Delivered{0};
	TAtomic<int32> Distinct{0};
	TAtomic<int64> LastTicks{MIN_int64};
	TAtomic<uint32> FlushCount{0};
};


UPDEndingWidget::UPDEndingWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Menu;
	bIsBackHandler = false;
	SetIsFocusable(true);
}

TSharedRef<SWidget> UPDEndingWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		/** WBP_Ending을 쓰지 못한 경우(네이티브 클래스로 생성됨)의 기본 화면입니다. */
		BuildTree();
	}
	else
	{
		BindAuthoredWidgets();
	}
	return Super::RebuildWidget();
}

void UPDEndingWidget::BindAuthoredWidgets()
{
	MovieImage = Cast<UImage>(GetWidgetFromName(TEXT("MovieImage")));
	CreditsCanvas = Cast<UCanvasPanel>(GetWidgetFromName(TEXT("CreditsCanvas")));
	CreditsBox = Cast<UVerticalBox>(GetWidgetFromName(TEXT("CreditsBox")));
	WaitingText = Cast<UTextBlock>(GetWidgetFromName(TEXT("WaitingText")));
	SkipGroup = GetWidgetFromName(TEXT("SkipGroup"));
	SkipText = Cast<UTextBlock>(GetWidgetFromName(TEXT("SkipText")));
	SkipBar = Cast<UPDProgressBar>(GetWidgetFromName(TEXT("SkipBar")));
	FastForwardGroup = GetWidgetFromName(TEXT("FastForwardGroup"));
	if (!FastForwardGroup)
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Ending: %s has no FastForwardGroup; credits fast-forward hint hidden"), *GetClass()->GetName());
	}
	if (!MovieImage || !CreditsCanvas || !CreditsBox || !WaitingText || !SkipGroup || !SkipBar)
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Ending: %s is missing named widgets (Movie=%d Credits=%d/%d Waiting=%d Skip=%d Bar=%d)"),
			*GetClass()->GetName(), MovieImage != nullptr, CreditsCanvas != nullptr, CreditsBox != nullptr,
			WaitingText != nullptr, SkipGroup != nullptr, SkipBar != nullptr);
	}
	if (CreditsCanvas) CreditsCanvas->SetVisibility(ESlateVisibility::Collapsed);
	if (WaitingText) WaitingText->SetVisibility(ESlateVisibility::Collapsed);
	RefreshSkipHint();
}

void UPDEndingWidget::BuildTree()
{
	using namespace PDEndingWidget;
	UBorder* Root = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("EndingRoot"));
	Root->SetBrushColor(FLinearColor::Black);
	Root->SetPadding(FMargin(0.f));
	WidgetTree->RootWidget = Root;

	UOverlay* Layers = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("EndingLayers"));
	Root->SetContent(Layers);

	/** 영상: 1920x1080을 화면 비율에 맞춰 레터박스로 채웁니다. */
	UScaleBox* MovieScale = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("MovieScale"));
	MovieScale->SetStretch(EStretch::ScaleToFit);
	MovieImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MovieImage"));
	MovieImage->SetDesiredSizeOverride(MovieSize);
	MovieScale->SetContent(MovieImage);
	if (UOverlaySlot* MovieSlot = Layers->AddChildToOverlay(MovieScale))
	{
		MovieSlot->SetHorizontalAlignment(HAlign_Fill);
		MovieSlot->SetVerticalAlignment(VAlign_Fill);
	}

	/** 크레딧: 캔버스 위에서 세로 상자를 아래에서 위로 이동합니다. */
	CreditsCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CreditsCanvas"));
	CreditsBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CreditsBox"));
	if (UCanvasPanelSlot* BoxSlot = CreditsCanvas->AddChildToCanvas(CreditsBox))
	{
		BoxSlot->SetAnchors(FAnchors(0.5f, 0.f));
		BoxSlot->SetAlignment(FVector2D(0.5f, 0.f));
		BoxSlot->SetAutoSize(true);
	}
	CreditsCanvas->SetVisibility(ESlateVisibility::Collapsed);
	if (UOverlaySlot* CreditsSlot = Layers->AddChildToOverlay(CreditsCanvas))
	{
		CreditsSlot->SetHorizontalAlignment(HAlign_Fill);
		CreditsSlot->SetVerticalAlignment(VAlign_Fill);
	}

	/** 대기 문구: 본인 엔딩이 끝난 뒤 다른 플레이어를 기다립니다. */
	WaitingText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("WaitingText"));
	WaitingText->SetText(LOCTEXT("Waiting", "다른 플레이어를 기다리는 중..."));
	WaitingText->SetFont(MakeFont(this, 28, TEXT("Regular")));
	WaitingText->SetColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.8f, 0.8f, 1.f)));
	WaitingText->SetVisibility(ESlateVisibility::Collapsed);
	if (UOverlaySlot* WaitSlot = Layers->AddChildToOverlay(WaitingText))
	{
		WaitSlot->SetHorizontalAlignment(HAlign_Center);
		WaitSlot->SetVerticalAlignment(VAlign_Center);
	}

	/** 건너뛰기 안내(기본 화면): 오른쪽 아래 'SKIP' 글자와 그 밑의 얇은 진행 바. 디자인은 WBP_Ending에서 합니다. */
	UVerticalBox* SkipBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SkipGroup"));
	SkipText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SkipText"));
	SkipText->SetText(LOCTEXT("SkipLabel", "SKIP"));
	SkipText->SetFont(MakeFont(this, 20, TEXT("SemiBold")));
	SkipText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	SkipBox->AddChildToVerticalBox(SkipText)->SetHorizontalAlignment(HAlign_Center);
	SkipBar = WidgetTree->ConstructWidget<UPDProgressBar>(UPDProgressBar::StaticClass(), TEXT("SkipBar"));
	SkipBar->Style.DesiredSize = FVector2D(1.f, 3.f); // 폭은 SKIP 글자를 따릅니다.
	SkipBar->Style.CornerRadius = 1.5f;
	SkipBar->Style.OutlineWidth = 0.f;
	SkipBar->Style.FillColor = FLinearColor::White;
	SkipBar->SetPercent(0.f);
	if (UVerticalBoxSlot* BarSlot = SkipBox->AddChildToVerticalBox(SkipBar))
	{
		BarSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
		BarSlot->SetHorizontalAlignment(HAlign_Fill);
	}
	SkipGroup = SkipBox;
	if (UOverlaySlot* SkipSlot = Layers->AddChildToOverlay(SkipBox))
	{
		SkipSlot->SetHorizontalAlignment(HAlign_Right);
		SkipSlot->SetVerticalAlignment(VAlign_Bottom);
		SkipSlot->SetPadding(FMargin(0.f, 0.f, 60.f, 48.f));
	}

	/** 크레딧 빨리감기 안내(기본 화면): 같은 자리의 반투명 빨리감기 표시. 디자인은 WBP_Ending에서 합니다. */
	UTextBlock* FastForwardIcon = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FastForwardGroup"));
	FastForwardIcon->SetText(FText::FromString(TEXT("\u25B6\u25B6")));
	FastForwardIcon->SetFont(MakeFont(this, 22, TEXT("SemiBold")));
	FastForwardIcon->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	FastForwardGroup = FastForwardIcon;
	if (UOverlaySlot* FastSlot = Layers->AddChildToOverlay(FastForwardIcon))
	{
		FastSlot->SetHorizontalAlignment(HAlign_Right);
		FastSlot->SetVerticalAlignment(VAlign_Bottom);
		FastSlot->SetPadding(FMargin(0.f, 0.f, 60.f, 48.f));
	}
	RefreshSkipHint();
}

void UPDEndingWidget::StartEnding()
{
	if (Stage != EStage::None)
	{
		return;
	}
	GetDefault<UPDEndingSettings>()->LoadCreditLines(CreditLines);
	StopWorldSounds();
	BindApplicationActivation();
	EnterMovie();
	PublishSkipProgress(true);
}

void UPDEndingWidget::EnterMovie()
{
	SetStage(EStage::Movie);
	bRequireRelease = !HeldKeys.IsEmpty();
	HoldSeconds = 0.f;
	const UPDEndingSettings* Settings = GetDefault<UPDEndingSettings>();
	UMediaSource* Source = ResolveMediaSource(Settings->EndingMovie, Settings->FallbackMovieFile);
	if (!Source || !OpenMedia(Source))
	{
		HandleMovieOpenFailed(Source ? Source->GetUrl() : Settings->FallbackMovieFile);
		return;
	}
	RefreshSkipHint();
}

UMediaSource* UPDEndingWidget::ResolveMediaSource(const TSoftObjectPtr<UMediaSource>& Asset, const FString& FallbackFile)
{
	UMediaSource* Source = Asset.IsNull() ? nullptr : Asset.LoadSynchronous();
	if (Source && Source->Validate())
	{
		return Source;
	}
	if (FallbackFile.IsEmpty())
	{
		return nullptr;
	}
	const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / FallbackFile);
	if (!FPaths::FileExists(File))
	{
		UE_LOG(LogPDUI, Warning, TEXT("PD.Ending: media asset %s and fallback file %s are both unavailable"), *Asset.ToString(), *File);
		return nullptr;
	}
	UFileMediaSource* FileSource = NewObject<UFileMediaSource>(this);
	FileSource->SetFilePath(File);
	RuntimeSource = FileSource;
	UE_LOG(LogPDUI, Display, TEXT("PD.Ending: media asset %s unavailable, using file %s"), *Asset.ToString(), *File);
	return FileSource;
}

bool UPDEndingWidget::OpenMedia(UMediaSource* Source)
{
	StopMovie();
	MovieWatchdog = 0.f;
	bMovieStarted = false;
	RequestedRate = 1.f;
	AppliedRate = 1.f;
	bSeekFastForward = false;
	SeekFastForwardAccum = 0.f;
	MovieVolume = 1.f;
	bMovieAudioMuted = false;
	bMovieRevealed = false;
	LastObservedMovieTime = FTimespan::Zero();
	StallSeconds = 0.f;
	bStallWatchArmed = false;
	bStallRecoveryTried = false;

	MediaPlayer = NewObject<UMediaPlayer>(this);
	MediaPlayer->PlayOnOpen = true;
	MediaPlayer->SetLooping(false);
	MediaPlayer->OnEndReached.AddDynamic(this, &ThisClass::HandleMovieEnded);
	MediaPlayer->OnMediaOpenFailed.AddDynamic(this, &ThisClass::HandleMovieOpenFailed);

	MediaTexture = NewObject<UMediaTexture>(this);
	/** 배속 전환·포커스 변화로 잠깐 새 프레임이 없을 때 검게 지우지 않고 마지막 프레임을 유지합니다. */
	MediaTexture->AutoClear = false;
	MediaTexture->ClearColor = FLinearColor::Black;
	MediaTexture->SetMediaPlayer(MediaPlayer);
	MediaTexture->UpdateResource();

#if !UE_BUILD_SHIPPING
	VideoFrameStatSeconds = 0.f;
	if (PDEndingWidget::CVarLogVideoFrames.GetValueOnGameThread())
	{
		VideoFrameCounter = MakeShared<FPDEndingVideoFrameCounter, ESPMode::ThreadSafe>();
		MediaPlayer->GetPlayerFacade()->AddVideoSampleSink(VideoFrameCounter.ToSharedRef());
	}
#endif

	if (MovieImage)
	{
		FSlateBrush Brush;
		Brush.SetResourceObject(MediaTexture);
		Brush.ImageSize = PDEndingWidget::MovieSize;
		MovieImage->SetBrush(Brush);
		/** 첫 프레임이 들어오면 UpdateMovieReveal이 보이게 합니다(그 전에는 뒤의 검은 배경). */
		MovieImage->SetVisibility(ESlateVisibility::Hidden);
	}

	if (APlayerController* Owner = GetOwningPlayer())
	{
		MediaSound = NewObject<UMediaSoundComponent>(Owner, MakeUniqueObjectName(Owner, UMediaSoundComponent::StaticClass(), TEXT("EndingMovieSound")));
		MediaSound->bIsUISound = true;
		MediaSound->bAllowSpatialization = false;
		MediaSound->SetMediaPlayer(MediaPlayer);
		MediaSound->RegisterComponent();
		MediaSound->Start();
	}

	bPlayingMedia = MediaPlayer->OpenSource(Source);
	UE_LOG(LogPDUI, Display, TEXT("PD.Ending: %s opening %s (Ok=%d)"), Stage == EStage::Credits ? TEXT("credits movie") : TEXT("movie"),
		*Source->GetUrl(), bPlayingMedia);
	return bPlayingMedia;
}

void UPDEndingWidget::StopMovie()
{
	bPlayingMedia = false;
	if (MediaPlayer)
	{
		MediaPlayer->OnEndReached.RemoveAll(this);
		MediaPlayer->OnMediaOpenFailed.RemoveAll(this);
		MediaPlayer->Close();
	}
	/** 싱크는 약한 참조로 등록되므로 놓기만 하면 플레이어에서 빠집니다. */
	VideoFrameCounter.Reset();
	if (MediaSound)
	{
		MediaSound->Stop();
		MediaSound->DestroyComponent();
		MediaSound = nullptr;
	}
	if (MovieImage)
	{
		MovieImage->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPDEndingWidget::HandleMovieEnded()
{
	if (Stage == EStage::Movie)
	{
		UE_LOG(LogPDUI, Display, TEXT("PD.Ending: movie finished"));
		EnterCredits();
	}
	else if (Stage == EStage::Credits && bCreditsMovie)
	{
		UE_LOG(LogPDUI, Display, TEXT("PD.Ending: credits movie finished"));
		EnterWaiting();
	}
}

void UPDEndingWidget::HandleMovieOpenFailed(FString FailedUrl)
{
	if (Stage == EStage::Movie)
	{
		UE_LOG(LogPDUI, Error, TEXT("PD.Ending: movie failed to play (%s); continuing to credits"), *FailedUrl);
		EnterCredits();
	}
	else if (Stage == EStage::Credits && bCreditsMovie)
	{
		UE_LOG(LogPDUI, Error, TEXT("PD.Ending: credits movie failed to play (%s); using credits table"), *FailedUrl);
		EnterTextCredits();
	}
}

void UPDEndingWidget::EnterCredits()
{
	StopMovie();
	const UPDEndingSettings* Settings = GetDefault<UPDEndingSettings>();
	if (UMediaSource* Source = ResolveMediaSource(Settings->CreditsMovie, Settings->FallbackCreditsMovieFile))
	{
		SetStage(EStage::Credits);
		bCreditsMovie = true;
		/** 엔딩 영상을 건너뛰느라 누르고 있던 키로 바로 빨리 감지 않게, 한 번 뗀 뒤부터 받습니다. */
		bRequireRelease = !HeldKeys.IsEmpty();
		HoldSeconds = 0.f;
		if (OpenMedia(Source))
		{
			RefreshSkipHint();
			return;
		}
		UE_LOG(LogPDUI, Error, TEXT("PD.Ending: credits movie could not open (%s); using credits table"), *Source->GetUrl());
	}
	EnterTextCredits();
}

void UPDEndingWidget::EnterTextCredits()
{
	StopMovie();
	bCreditsMovie = false;
	if (CreditLines.IsEmpty() || !CreditsBox || !CreditsCanvas)
	{
		UE_LOG(LogPDUI, Display, TEXT("PD.Ending: credits empty, skipped"));
		EnterWaiting();
		return;
	}
	SetStage(EStage::Credits);
	bRequireRelease = !HeldKeys.IsEmpty();
	HoldSeconds = 0.f;
	CreditsOffset = 0.f;
	CreditsBox->ClearChildren();
	for (const FPDCreditLine& Line : CreditLines)
	{
		if (Line.Style == EPDCreditLineStyle::Spacer)
		{
			USpacer* Gap = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
			Gap->SetSize(FVector2D(1.f, 48.f));
			CreditsBox->AddChildToVerticalBox(Gap);
			continue;
		}
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Text->SetText(Line.Text);
		Text->SetJustification(ETextJustify::Center);
		const bool bTitle = Line.Style == EPDCreditLineStyle::Title;
		const bool bRole = Line.Style == EPDCreditLineStyle::Role;
		Text->SetFont(PDEndingWidget::MakeFont(this, bTitle ? 56 : bRole ? 24 : 34, bTitle || !bRole ? TEXT("Bold") : TEXT("Regular")));
		Text->SetColorAndOpacity(FSlateColor(bRole ? FLinearColor(0.65f, 0.7f, 0.75f, 1.f) : FLinearColor::White));
		if (UVerticalBoxSlot* LineSlot = CreditsBox->AddChildToVerticalBox(Text))
		{
			LineSlot->SetHorizontalAlignment(HAlign_Center);
			LineSlot->SetPadding(FMargin(0.f, bTitle ? 24.f : bRole ? 18.f : 4.f, 0.f, bTitle ? 24.f : 4.f));
		}
	}
	CreditsBox->SetRenderTranslation(FVector2D(0.f, 100000.f)); // 첫 Tick에서 화면 아래로 정렬하기 전까지 숨김
	CreditsCanvas->SetVisibility(ESlateVisibility::HitTestInvisible);
	UE_LOG(LogPDUI, Display, TEXT("PD.Ending: credits started (%d lines)"), CreditLines.Num());
	RefreshSkipHint();
}

void UPDEndingWidget::EnterWaiting()
{
	StopMovie();
	SetStage(EStage::Waiting);
	HoldSeconds = 0.f;
	if (CreditsCanvas) CreditsCanvas->SetVisibility(ESlateVisibility::Collapsed);
	if (WaitingText) WaitingText->SetVisibility(ESlateVisibility::HitTestInvisible);
	RefreshSkipHint();
	if (!bFinishedNotified)
	{
		bFinishedNotified = true;
		UE_LOG(LogPDUI, Display, TEXT("PD.Ending: local ending finished"));
		OnFinished.Broadcast();
	}
}

void UPDEndingWidget::SkipCurrentStage()
{
	UE_LOG(LogPDUI, Display, TEXT("PD.Ending: skip stage %d"), static_cast<int32>(Stage));
	if (Stage == EStage::Movie) EnterCredits();
	else if (Stage == EStage::Credits) EnterWaiting();
}

void UPDEndingWidget::SetStage(const EStage NewStage)
{
	Stage = NewStage;
	StageSeconds = 0.f;
	static const FName StageNames[] = {TEXT("None"), TEXT("Movie"), TEXT("Credits"), TEXT("Waiting")};
	OnEndingStageChanged(StageNames[static_cast<uint8>(NewStage)]);
}

void UPDEndingWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	StageSeconds += InDeltaTime;
	if (bPlayingMedia && (Stage == EStage::Movie || Stage == EStage::Credits))
	{
		MovieWatchdog += InDeltaTime;
		bMovieStarted |= MediaPlayer && MediaPlayer->IsPlaying();
		if ((!bMovieStarted && MovieWatchdog > PDEndingWidget::MovieOpenTimeout) || MovieWatchdog > PDEndingWidget::MovieHardLimit)
		{
			HandleMovieOpenFailed(TEXT("timeout"));
		}
		else if (bMovieStarted && MediaPlayer && !MediaPlayer->IsPlaying() && !MediaPlayer->IsPreparing() && !MediaPlayer->IsBuffering()
			&& MediaPlayer->GetTime() >= MediaPlayer->GetDuration() - FTimespan::FromMilliseconds(100))
		{
			HandleMovieEnded();
		}
	}

	if (Stage == EStage::Credits)
	{
		UpdateCreditsRate(InDeltaTime);
	}
	if (bPlayingMedia && (Stage == EStage::Movie || Stage == EStage::Credits))
	{
		UpdateMovieReveal();
		UpdateMovieAudio(InDeltaTime);
		UpdateStallWatch(InDeltaTime);
		TickVideoFrameStats(InDeltaTime);
	}
	if (Stage == EStage::Credits && !bCreditsMovie && CreditsBox)
	{
		const float Height = MyGeometry.GetLocalSize().Y;
		const float BoxHeight = CreditsBox->GetDesiredSize().Y;
		CreditsOffset += GetDefault<UPDEndingSettings>()->CreditsScrollSpeed * AppliedRate * InDeltaTime;
		CreditsBox->SetRenderTranslation(FVector2D(0.f, Height - CreditsOffset));
		if (BoxHeight > 0.f && CreditsOffset > Height + BoxHeight)
		{
			EnterWaiting();
		}
	}

	/** 길게 눌러 건너뛰기는 엔딩 영상에서만 합니다. 크레딧은 빨리 감기만 합니다. */
	if (Stage == EStage::Movie)
	{
		HoldSeconds = IsSkipHeld() ? HoldSeconds + InDeltaTime : 0.f;
		if (HoldSeconds >= GetDefault<UPDEndingSettings>()->SkipHoldSeconds)
		{
			HoldSeconds = 0.f;
			SkipCurrentStage();
		}
	}
	else
	{
		HoldSeconds = 0.f;
	}
	RefreshSkipHint();
	PublishSkipProgress(false);

	/** 영상 소리(UI 소리)만 남기고 보스 사망음·전투음 등 월드 소리를 주기적으로 끕니다. */
	if (Stage != EStage::None)
	{
		WorldSoundTimer -= InDeltaTime;
		if (WorldSoundTimer <= 0.f)
		{
			StopWorldSounds();
		}
	}
}

void UPDEndingWidget::UpdateCreditsRate(const float DeltaSeconds)
{
	const float Wanted = IsFastForwarding() ? FMath::Max(1.f, GetDefault<UPDEndingSettings>()->CreditsFastForwardRate) : 1.f;
	if (!bCreditsMovie)
	{
		AppliedRate = Wanted;
		return;
	}
	if (!MediaPlayer || !bMovieStarted)
	{
		return;
	}
	if (!FMath::IsNearlyEqual(Wanted, RequestedRate))
	{
		RequestedRate = Wanted;
		AppliedRate = ApplyMediaRate(Wanted);
		/** 플레이어가 1배속보다 빠르게 못 돌리면 일정 간격으로 앞으로 탐색해 같은 배속을 흉내 냅니다. */
		bSeekFastForward = Wanted > 1.f && AppliedRate <= 1.01f;
		SeekFastForwardAccum = 0.f;
		UE_LOG(LogPDUI, Display, TEXT("PD.Ending: credits rate wanted=%.2f applied=%.2f seek=%d"), Wanted, AppliedRate, bSeekFastForward);
		if (bSeekFastForward) AppliedRate = Wanted;
		/** 배속을 바꾼 직후의 재생 시간은 낡을 수 있으므로 정지 감시를 처음부터 다시 잡습니다. */
		LastObservedMovieTime = MediaPlayer->GetTime();
		StallSeconds = 0.f;
		bStallWatchArmed = false;
		bStallRecoveryTried = false;
	}
	if (bSeekFastForward)
	{
		SeekFastForwardAccum += DeltaSeconds;
		if (SeekFastForwardAccum >= PDEndingWidget::SeekFastForwardInterval)
		{
			const FTimespan Step = FTimespan::FromSeconds(SeekFastForwardAccum * (RequestedRate - 1.f));
			SeekFastForwardAccum = 0.f;
			const FTimespan Target = MediaPlayer->GetTime() + Step;
			const FTimespan Duration = MediaPlayer->GetDuration();
			if (Duration > FTimespan::Zero() && Target >= Duration - FTimespan::FromMilliseconds(200))
			{
				HandleMovieEnded();
				return;
			}
			MediaPlayer->Seek(Target);
		}
	}
}

float UPDEndingWidget::ApplyMediaRate(const float Wanted)
{
	if (!MediaPlayer)
	{
		return 1.f;
	}
	if (Wanted <= 1.f)
	{
		MediaPlayer->SetRate(1.f);
		return 1.f;
	}
	/** 소리를 유지하는 배속을 먼저, 안 되면 프레임을 건너뛰는(소리 없을 수 있는) 배속을 씁니다. */
	for (const bool bUnthinned : {true, false})
	{
		if (MediaPlayer->SupportsRate(Wanted, bUnthinned) && MediaPlayer->SetRate(Wanted))
		{
			return Wanted;
		}
	}
	float Best = 1.f;
	for (const bool bUnthinned : {true, false})
	{
		TArray<FFloatRange> Ranges;
		MediaPlayer->GetSupportedRates(Ranges, bUnthinned);
		for (const FFloatRange& Range : Ranges)
		{
			if (Range.HasUpperBound())
			{
				Best = FMath::Max(Best, FMath::Min(Wanted, Range.GetUpperBoundValue()));
			}
			else if (Range.HasLowerBound() && Range.GetLowerBoundValue() <= Wanted)
			{
				Best = FMath::Max(Best, Wanted);
			}
		}
	}
	if (Best > 1.01f && MediaPlayer->SetRate(Best))
	{
		return Best;
	}
	MediaPlayer->SetRate(1.f);
	return 1.f;
}

float UPDEndingWidget::GetSkipProgress() const
{
	const float Required = GetDefault<UPDEndingSettings>()->SkipHoldSeconds;
	return Required > 0.f ? FMath::Clamp(HoldSeconds / Required, 0.f, 1.f) : 0.f;
}

void UPDEndingWidget::PublishSkipProgress(const bool bForce)
{
	const bool bFastForward = IsFastForwarding();
	if (bForce || bFastForward != bLastPublishedFastForward)
	{
		bLastPublishedFastForward = bFastForward;
		if (bApplySkipOpacity && FastForwardGroup)
		{
			FastForwardGroup->SetRenderOpacity(bFastForward ? SkipHoldingOpacity : SkipIdleOpacity);
		}
		OnFastForwardChanged(bFastForward, bFastForward ? FMath::Max(AppliedRate, RequestedRate) : 1.f);
	}
	const float Progress = GetSkipProgress();
	const bool bHolding = IsSkipHeld() && Stage == EStage::Movie;
	if (!bForce && FMath::IsNearlyEqual(Progress, LastPublishedProgress, 0.001f) && bHolding == bLastPublishedHolding)
	{
		return;
	}
	LastPublishedProgress = Progress;
	bLastPublishedHolding = bHolding;
	if (SkipBar)
	{
		SkipBar->SetPercent(Progress);
		SkipBar->SnapToTarget();
	}
	if (bApplySkipOpacity && SkipGroup)
	{
		SkipGroup->SetRenderOpacity(bHolding ? SkipHoldingOpacity : SkipIdleOpacity);
	}
	OnSkipProgressChanged(Progress, bHolding);
}

void UPDEndingWidget::RefreshSkipHint()
{
	/** 엔딩 영상에는 SKIP, 크레딧에는 빨리감기 안내. 단계 시작 직후에는 숨기되, 이미 누르고 있으면 바로 보여 줍니다. */
	const bool bReveal = StageSeconds >= SkipRevealDelay || IsSkipHeld();
	const auto Apply = [](UWidget* Widget, const bool bShow)
	{
		const ESlateVisibility Wanted = bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
		if (Widget && Widget->GetVisibility() != Wanted)
		{
			Widget->SetVisibility(Wanted);
		}
	};
	Apply(SkipGroup, Stage == EStage::Movie && bReveal);
	Apply(FastForwardGroup, Stage == EStage::Credits && bReveal);
}

void UPDEndingWidget::StopWorldSounds()
{
	WorldSoundTimer = 0.25f;
	if (UWorld* World = GetWorld())
	{
		if (FAudioDeviceHandle Device = World->GetAudioDevice())
		{
			/** false: bIsUISound 소리(엔딩 영상 소리)는 멈추지 않습니다. */
			Device->StopAllSounds(false);
		}
	}
}

void UPDEndingWidget::BindApplicationActivation()
{
	if (ActivationHandle.IsValid() || !FSlateApplication::IsInitialized())
	{
		return;
	}
	ActivationHandle = FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(this, &ThisClass::HandleApplicationActivationChanged);
}

void UPDEndingWidget::UnbindApplicationActivation()
{
	if (ActivationHandle.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnApplicationActivationStateChanged().Remove(ActivationHandle);
	}
	ActivationHandle.Reset();
}

void UPDEndingWidget::HandleApplicationActivationChanged(const bool bAppActive)
{
	if (Stage == EStage::None)
	{
		return;
	}
	if (!bAppActive)
	{
		/** 알트탭 중의 키 뗌은 들어오지 않으므로 누름 상태를 모두 풀어 빨리감기·SKIP 게이지가 붙어 있지 않게 합니다. */
		const int32 HeldCount = HeldKeys.Num();
		HeldKeys.Reset();
		HoldSeconds = 0.f;
		bRequireRelease = false;
		UE_LOG(LogPDUI, Display, TEXT("PD.Ending: app deactivated (stage %d, released %d held keys)"), static_cast<int32>(Stage), HeldCount);
		RefreshSkipHint();
		PublishSkipProgress(true);
		return;
	}

	bool bResumed = false;
	if (bPlayingMedia && MediaPlayer && bMovieStarted && !MediaPlayer->IsPlaying() && !MediaPlayer->IsPreparing() && !MediaPlayer->IsBuffering())
	{
		const FTimespan Duration = MediaPlayer->GetDuration();
		if (Duration <= FTimespan::Zero() || MediaPlayer->GetTime() < Duration - FTimespan::FromMilliseconds(200))
		{
			bResumed = MediaPlayer->Play();
		}
	}
	if (Stage == EStage::Credits && bCreditsMovie)
	{
		/** 다음 Tick에서 지금 누름 상태(대개 1배속)에 맞는 배속을 플레이어에 다시 적용합니다. */
		RequestedRate = 0.f;
	}
	if (MediaPlayer)
	{
		LastObservedMovieTime = MediaPlayer->GetTime();
	}
	StallSeconds = 0.f;
	bStallWatchArmed = false;
	bStallRecoveryTried = false;
	UE_LOG(LogPDUI, Display, TEXT("PD.Ending: app activated (stage %d, playing=%d, resumed=%d)"), static_cast<int32>(Stage),
		MediaPlayer && MediaPlayer->IsPlaying(), bResumed);
}

void UPDEndingWidget::UpdateMovieReveal()
{
	if (bMovieRevealed || !MovieImage)
	{
		return;
	}
	const bool bHasFrame = MediaTexture && MediaTexture->GetWidth() > 0;
	if (bHasFrame || (bMovieStarted && MovieWatchdog > PDEndingWidget::RevealFallbackSeconds))
	{
		bMovieRevealed = true;
		MovieImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		UE_LOG(LogPDUI, Display, TEXT("PD.Ending: video shown (first frame=%d, after %.2fs)"), bHasFrame, MovieWatchdog);
	}
}

void UPDEndingWidget::UpdateMovieAudio(const float DeltaSeconds)
{
	if (!MediaSound)
	{
		return;
	}
	const bool bMute = Stage == EStage::Credits && bCreditsMovie && AppliedRate > 1.01f;
	if (bMute != bMovieAudioMuted)
	{
		bMovieAudioMuted = bMute;
		UE_LOG(LogPDUI, Display, TEXT("PD.Ending: credits audio %s (rate=%.2f)"), bMute ? TEXT("fading out") : TEXT("fading in"), AppliedRate);
	}
	const float Target = bMute ? 0.f : 1.f;
	if (MovieVolume != Target)
	{
		MovieVolume = FMath::FInterpConstantTo(MovieVolume, Target, DeltaSeconds, 1.f / PDEndingWidget::MovieAudioFadeSeconds);
		MediaSound->SetVolumeMultiplier(MovieVolume);
	}
}

void UPDEndingWidget::UpdateStallWatch(const float DeltaSeconds)
{
	/** 빨리감기 중에는 플레이어가 재생 시간을 갱신하지 않을 수 있어 감시하지 않습니다. */
	if (!MediaPlayer || !bMovieStarted || AppliedRate > 1.01f || bSeekFastForward || !MediaPlayer->IsPlaying())
	{
		StallSeconds = 0.f;
		return;
	}
	const FTimespan Now = MediaPlayer->GetTime();
	if (Now != LastObservedMovieTime)
	{
		LastObservedMovieTime = Now;
		StallSeconds = 0.f;
		bStallWatchArmed = true;
		bStallRecoveryTried = false;
		return;
	}
	if (!bStallWatchArmed || bStallRecoveryTried)
	{
		return;
	}
	StallSeconds += DeltaSeconds;
	if (StallSeconds > PDEndingWidget::StallSeconds)
	{
		bStallRecoveryTried = true;
		UE_LOG(LogPDUI, Warning, TEXT("PD.Ending: playback stalled at %.2fs for %.1fs; seeking there and resuming"), Now.GetTotalSeconds(), StallSeconds);
		MediaPlayer->Seek(Now);
		MediaPlayer->Play();
	}
}

void UPDEndingWidget::TickVideoFrameStats(const float DeltaSeconds)
{
#if !UE_BUILD_SHIPPING
	if (!VideoFrameCounter.IsValid())
	{
		return;
	}
	VideoFrameStatSeconds += DeltaSeconds;
	if (VideoFrameStatSeconds < 1.f)
	{
		return;
	}
	const int32 Delivered = VideoFrameCounter->Delivered.Exchange(0);
	const int32 Distinct = VideoFrameCounter->Distinct.Exchange(0);
	const int64 LastTicks = VideoFrameCounter->LastTicks.Load();
	UE_LOG(LogPDUI, Display, TEXT("PD.Ending: video frames stage=%d rate=%.2f delivered=%.1f/s distinct=%.1f/s sample=%.2fs player=%.2fs flushes=%u"),
		static_cast<int32>(Stage), AppliedRate, Delivered / VideoFrameStatSeconds, Distinct / VideoFrameStatSeconds,
		LastTicks == MIN_int64 ? -1.0 : FTimespan(LastTicks).GetTotalSeconds(), MediaPlayer ? MediaPlayer->GetTime().GetTotalSeconds() : -1.0,
		VideoFrameCounter->FlushCount.Load());
	VideoFrameStatSeconds = 0.f;
#endif
}

bool UPDEndingWidget::IsConsoleKey(const FKey& Key)
{
	if (Key == EKeys::Tilde) return true;
	if (const UInputSettings* Settings = GetDefault<UInputSettings>())
	{
		return Settings->ConsoleKeys.Contains(Key);
	}
	return false;
}

bool UPDEndingWidget::IsModifierKey(const FKey& Key)
{
	return Key == EKeys::LeftAlt || Key == EKeys::RightAlt || Key == EKeys::LeftCommand || Key == EKeys::RightCommand;
}

bool UPDEndingWidget::HandleSkipInputDown(const FKey& Key, const bool bRepeat)
{
	if (IsConsoleKey(Key)) return false;
	/** 알트탭 때 Alt 뗌은 포커스를 잃어 들어오지 않으므로 조합키는 누름으로 세지 않습니다(삼키기만 합니다). */
	if (IsModifierKey(Key)) return true;
	if (!bRepeat) HeldKeys.Add(Key);
	return true;
}

bool UPDEndingWidget::HandleSkipInputUp(const FKey& Key)
{
	if (IsConsoleKey(Key)) return false;
	if (IsModifierKey(Key)) return true;
	HeldKeys.Remove(Key);
	if (HeldKeys.IsEmpty())
	{
		bRequireRelease = false;
	}
	return true;
}

UWidget* UPDEndingWidget::NativeGetDesiredFocusTarget() const
{
	return const_cast<UPDEndingWidget*>(this);
}

/**
 * 평소에는 UI 입력 전처리기가 먼저 받아 HandleSkipInput*으로 보냅니다(포커스와 무관).
 * 아래는 전처리기를 거치지 않는 경우를 위한 예비 경로이며, 같은 키를 두 번 넣어도 집합이라 안전합니다.
 */
FReply UPDEndingWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	return HandleSkipInputDown(Event.GetKey(), Event.IsRepeat()) ? FReply::Handled() : FReply::Unhandled();
}

FReply UPDEndingWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	return IsConsoleKey(Event.GetKey()) ? FReply::Unhandled() : FReply::Handled();
}

FReply UPDEndingWidget::NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event)
{
	return HandleSkipInputUp(Event.GetKey()) ? FReply::Handled() : FReply::Unhandled();
}

FReply UPDEndingWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	HandleSkipInputDown(Event.GetEffectingButton(), false);
	return FReply::Handled();
}

FReply UPDEndingWidget::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	HandleSkipInputUp(Event.GetEffectingButton());
	return FReply::Handled();
}

void UPDEndingWidget::NativeOnDeactivated()
{
	UnbindApplicationActivation();
	StopMovie();
	OnFinished.Clear();
	SetStage(EStage::None);
	bFinishedNotified = false;
	bRequireRelease = false;
	HoldSeconds = 0.f;
	HeldKeys.Reset();
	WorldSoundTimer = 0.f;
	bCreditsMovie = false;
	RequestedRate = 1.f;
	AppliedRate = 1.f;
	bSeekFastForward = false;
	if (CreditsCanvas) CreditsCanvas->SetVisibility(ESlateVisibility::Collapsed);
	if (WaitingText) WaitingText->SetVisibility(ESlateVisibility::Collapsed);
	RefreshSkipHint();
	PublishSkipProgress(true);
	Super::NativeOnDeactivated();
}

void UPDEndingWidget::NativeDestruct()
{
	UnbindApplicationActivation();
	StopMovie();
	HeldKeys.Reset();
	Super::NativeDestruct();
}

#undef LOCTEXT_NAMESPACE
