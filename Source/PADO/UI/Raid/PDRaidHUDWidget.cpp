#include "UI/Raid/PDRaidHUDWidget.h"
#include "GameFramework/GameStateBase.h"
#include "Map/PDMapPingState.h"
#include "Core/Raid/Struct/PDRaidExtractionMessage.h"
#include "Core/GameplayMessage/PDGameplayMessageTags.h"
#include "Character/PDPlayerController.h"
#include "Components/AudioComponent.h"
#include "UI/Common/PDUIAudio.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Raid/PDHUDContrast.h"
#include "UI/Common/PDKeyHintWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "Engine/LocalPlayer.h"
#include "Internationalization/StringTable.h"
#include "Engine/World.h"
#include "Settings/PDGameUserSettings.h"
#include "Styling/CoreStyle.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDUISettings.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UObject/ConstructorHelpers.h"
#include "AI/PDAICharacterBase.h"
#include "Character/Struct/PDLifeStateChangedMessage.h"
#include "Character/Tag/PDCharacterGameplayTags.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

UPDRaidHUDWidget::UPDRaidHUDWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Game;
	GameMouseCaptureMode = EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown;
	CompassDownedDistanceFont = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 10.95f);
	static ConstructorHelpers::FObjectFinder<UStringTable> Table(TEXT("/Game/PADO/UI/Localization/ST_RaidHUD.ST_RaidHUD"));
	TextTable = Table.Object;
	static ConstructorHelpers::FClassFinder<UUserWidget> DefaultLootPrompt(TEXT("/Game/PADO/UI/Raid/WBP_RaidLootPrompt"));
	LootPromptLayoutClass = DefaultLootPrompt.Class;
	static ConstructorHelpers::FClassFinder<UPDKeyHintWidget> DefaultKeyHint(TEXT("/Game/PADO/UI/Raid/WBP_RaidHUD_KeyHint"));
	KeyHintClass = DefaultKeyHint.Succeeded() ? DefaultKeyHint.Class.Get() : UPDKeyHintWidget::StaticClass();
	// 선택한 일반·머리·막힘 음원을 기본값과 쿠킹 참조로 유지한다.
	static ConstructorHelpers::FObjectFinder<USoundBase> DefaultHit(TEXT("/Game/PADO/Audio/HitFeedback/SW_Hit_Normal.SW_Hit_Normal"));
	static ConstructorHelpers::FObjectFinder<USoundBase> DefaultHead(TEXT("/Game/PADO/Audio/HitFeedback/SW_Hit_Headshot.SW_Hit_Headshot"));
	static ConstructorHelpers::FObjectFinder<USoundBase> DefaultBlocked(TEXT("/Game/PADO/Audio/HitFeedback/SW_Hit_Blocked.SW_Hit_Blocked"));
	HitSound = DefaultHit.Object;
	HeadshotSound = DefaultHead.Object;
	BlockedSound = DefaultBlocked.Object;
}

TSharedRef<SWidget> UPDRaidHUDWidget::RebuildWidget()
{
	// The configured screen and the native compatibility path share one saved layout.
	const TCHAR* LayoutPath = TEXT("/Game/PADO/UI/Raid/WBP_RaidHUD.WBP_RaidHUD_C");
	const bool bInstallDefaultLayout = !WidgetTree || !WidgetTree->RootWidget;
	if (PDUIAuthored::Install(*this, LayoutPath) && bInstallDefaultLayout && !GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint))
	{
		if (const UClass* AuthoredClass = LoadClass<UPDRaidHUDWidget>(nullptr, LayoutPath))
		{
			const auto* SavedHUD = AuthoredClass->GetDefaultObject<UPDRaidHUDWidget>();
			AmmoGradeColors = SavedHUD->AmmoGradeColors;
			AmmoLabelColorRole = SavedHUD->AmmoLabelColorRole;
			AmmoFocusedColorRole = SavedHUD->AmmoFocusedColorRole;
		}
	}
	AuthoredScales.Reset();
	bWeaponStackInitialized = false;
	if (!WidgetTree->RootWidget) WidgetTree->RootWidget = WidgetTree->ConstructWidget<UCanvasPanel>();
	LootPrompt = Cast<UPDInteractionPromptWidget>(GetWidgetFromName(TEXT("LootPrompt")));
	if (!LootPrompt)
	{
		auto* Canvas = Cast<UCanvasPanel>(WidgetTree->RootWidget);
		if (!Canvas)
		{
			// 커스텀 HUD의 기존 루트도 보존하면서 화면 전체에 안내를 얹는다.
			UWidget* PreviousRoot = WidgetTree->RootWidget;
			Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
			WidgetTree->RootWidget = Canvas;
			auto* PreviousSlot = Canvas->AddChildToCanvas(PreviousRoot);
			PreviousSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
			PreviousSlot->SetOffsets(FMargin(0.f));
		}
		LootPrompt = WidgetTree->ConstructWidget<UPDInteractionPromptWidget>();
		auto* PromptSlot = Canvas->AddChildToCanvas(LootPrompt);
		PromptSlot->SetAutoSize(true);
		PromptSlot->SetZOrder(20);
		LootPrompt->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (LootPromptLayoutClass)
	{
		LootPrompt->LayoutClass = LootPromptLayoutClass;
	}
	if (auto* PromptSlot = Cast<UCanvasPanelSlot>(LootPrompt->Slot))
	{
		PromptSlot->SetAlignment(FVector2D(.5f, .5f));
	}
	BindCompassDownedMarkerAnchor();
	BindFieldExitStatusAnchor();
	TSharedRef<SWidget> Slate = Super::RebuildWidget();
	TeammateName = Cast<UTextBlock>(GetWidgetFromName(TEXT("TeammateName")));
	BindMemberRows();
	BindEquipmentAndLists();
	BindKeyHints();
	BindReticleWidgets();
	return Slate;
}

void UPDRaidHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UGameplayMessageSubsystem::HasInstance(this))
	{
		auto& Messages = UGameplayMessageSubsystem::Get(this);
		LifeStateHandle = Messages.RegisterListener<FPDLifeStateChangedMessage>(
			TAG_PD_Message_Character_LifeStateChanged, this, &ThisClass::HandleLifeStateMessage);
		const FGameplayTag ExtractionTags[] = {
			PADOGameplayMessageTags::RaidExtractionStartedMessage, PADOGameplayMessageTags::RaidExtractionCancelledMessage,
			PADOGameplayMessageTags::RaidExtractionCompletedMessage
		};
		for (const FGameplayTag Tag : ExtractionTags)
		{
			ExtractionAudioHandles.Add(Messages.RegisterListener<FPDRaidExtractionMessage>(Tag, this, &ThisClass::HandleExtractionAudio));
		}
	}
	AdaptiveContrast = FPDHUDContrast::Create(*this);
	// 카메라 방위와 전환 애니메이션은 매 프레임 달라져 Slate 페인트 캐시에 남기지 않는다.
	ForceVolatile(true);
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>()) ViewModel = UI->FindOrCreateViewModel<UPDRaidHUDViewModel>();
	}
	if (ViewModel)
	{
		ViewModel->DamageNumberDuration=DamageNumberDuration;
		ViewModel->Refresh();
		HitFeedbackHandle = ViewModel->OnConfirmedHit.AddUObject(this, &ThisClass::HandleConfirmedHit);
	}
}

void UPDRaidHUDWidget::NativeTick(const FGeometry& Geometry, float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);
	KillFeedbackRemaining = FMath::Max(0.f, KillFeedbackRemaining - DeltaSeconds);
	AdvanceDamageDirections(DeltaSeconds);
	RefreshDamageDirectionWidgets(Geometry);
	AdvanceAttackerMarkers(DeltaSeconds, GetDamageDirectionPawn());
	RefreshFieldExitStatus(GetDamageDirectionPawn());
	RefreshFieldExitStatusWidget();
	RefreshWorldPrompts(Geometry, DeltaSeconds);
	if (!ViewModel) return;
	ViewModel->DamageNumberDuration=DamageNumberDuration;
	ViewModel->AdvanceUI(DeltaSeconds);
	RefreshRemaining -= DeltaSeconds;
	if (RefreshRemaining <= 0.f)
	{
		ViewModel->Refresh();
		RefreshMapPingAudio();
		RefreshRemaining = .1f;
	}
	ViewModel->RefreshTimedAction();
	ViewModel->RefreshExtraction();
	ViewModel->RefreshBreath();
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (const auto* UI = Player->GetSubsystem<UPDUISubsystem>(); UI && UI->IsWindowOpen()) ViewModel->CancelLists();
	}
	RefreshVisuals(*ViewModel, Geometry, false, DeltaSeconds);
	if (AdaptiveContrast) AdaptiveContrast->Update(DeltaSeconds);
}

void UPDRaidHUDWidget::NativeDestruct()
{
	AdaptiveContrast.Reset();
	LifeStateHandle.Unregister();
	for (auto& Handle : ExtractionAudioHandles) Handle.Unregister();
	ExtractionAudioHandles.Reset();
	StopExtractionAudio();
	HeardMapPings.Reset();
	KillFeedbackRemaining = 0.f;
	RefreshReticle(0.f, 0.f);
	DamageDirections.Reset();
	DamageDirectionPawn.Reset();
	LootPromptPawn.Reset();
	AllyMarkers.Reset();
	CompassDownedMarkers.Reset();
	LootPromptRefreshRemaining = 0.f;
	HideLootPrompt();
	if (ViewModel) ViewModel->OnConfirmedHit.Remove(HitFeedbackHandle);
	HitFeedbackHandle.Reset();
	Super::NativeDestruct();
}

float UPDRaidHUDWidget::GetHitMarkerSeconds(const EPDHitMarkerKind Kind) const
{
	return FMath::Max(0.f, HitMarkerDurations.FindRef(Kind));
}

void UPDRaidHUDWidget::HandleConfirmedHit()
{
	if (!ViewModel) return;
	ViewModel->HitFeedbackRemaining = GetHitMarkerSeconds(ViewModel->HitMarkerKind);
	if (HitSoundVolume <= 0.f) return;
	const EPDHitMarkerKind Kind = ViewModel->HitMarkerKind;
	USoundBase* Sound = Kind == EPDHitMarkerKind::Head && HeadshotSound ? HeadshotSound.Get()
		: Kind == EPDHitMarkerKind::Blocked && BlockedSound ? BlockedSound.Get() : HitSound.Get();
	if (Sound) UGameplayStatics::PlaySound2D(this, Sound, HitSoundVolume * (Kind == EPDHitMarkerKind::Head ? 1.f : NonHeadHitSoundGain));
}

void UPDRaidHUDWidget::HandleLifeStateMessage(FGameplayTag, const FPDLifeStateChangedMessage& Message)
{
	// Health depletion can mean downed. Use the existing applied death message instead.
	const APlayerController* PC = ViewModel ? ViewModel->GetOwningPlayerController() : GetOwningPlayer();
	if (!PC || !Message.Character || !Message.Character->IsA<APDAICharacterBase>()
		|| Message.NewState != EPDLifeState::Dead || Message.PreviousState == EPDLifeState::Dead
		|| !Message.Instigator || (Message.Instigator != PC && Message.Instigator != PC->PlayerState && Message.Instigator != PC->GetPawn())) return;
	KillFeedbackRemaining = FMath::Max(0.f, KillFeedbackDuration);
	if (KillSound && KillSoundVolume > 0.f) UGameplayStatics::PlaySound2D(this, KillSound, KillSoundVolume);
}

void UPDRaidHUDWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (IsDesignTime())
	{
		HideLootPrompt();
		RefreshDesignerPreview();
	}
}

void UPDRaidHUDWidget::HandleExtractionAudio(const FGameplayTag Tag, const FPDRaidExtractionMessage& Message)
{
	const APlayerController* Player = GetOwningPlayer();
	UWorld* World = GetWorld();
	if (!Player || !World || !Message.PlayerState || Player->PlayerState != Message.PlayerState) return;

	StopExtractionAudio();
	if (Tag == PADOGameplayMessageTags::RaidExtractionCompletedMessage)
	{
		return;
	}
	if (Tag == PADOGameplayMessageTags::RaidExtractionStartedMessage)
	{
		const AGameStateBase* State = World->GetGameState();
		const double Remaining = State ? Message.ExtractionEndServerTime - State->GetServerWorldTimeSeconds()
			: Message.ExtractionDurationSeconds;
		if (Remaining <= 0.0) return;
		ExtractionAudio = PDUIAudio::Spawn(this, EPDUIFeedbackSound::ExtractionStart);
	}
}

void UPDRaidHUDWidget::StopExtractionAudio()
{
	if (UAudioComponent* Audio = ExtractionAudio.Get()) Audio->FadeOut(.06f, 0.f);
	ExtractionAudio.Reset();
}

void UPDRaidHUDWidget::RefreshMapPingAudio()
{
	TArray<FPDMapPing> Pings;
	if (const APDMapPingState* State = APDMapPingState::Find(GetWorld())) State->GetCurrentPings(Pings);
	TMap<TWeakObjectPtr<APlayerState>, uint32> Current;
	bool bNewPing = false;
	for (const FPDMapPing& Ping : Pings)
	{
		const TWeakObjectPtr<APlayerState> Owner(Ping.Owner.Get());
		const uint32* Previous = HeardMapPings.Find(Owner);
		bNewPing |= !Previous || *Previous != Ping.Revision;
		Current.Add(Owner, Ping.Revision);
	}
	HeardMapPings = MoveTemp(Current);
	if (bNewPing) PDUIAudio::Play(this, EPDUIFeedbackSound::MapPing);
}
