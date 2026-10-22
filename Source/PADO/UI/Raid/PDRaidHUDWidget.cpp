#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Common/PDInputKeyWidget.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/FontFace.h"
#include "Engine/LocalPlayer.h"
#include "Internationalization/StringTable.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Fonts/CompositeFont.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Settings/PDGameUserSettings.h"
#include "Settings/PDAudioSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Map/PDMapPingState.h"
#include "UI/Map/PDMapUIUtils.h"
#include "Sound/SoundWaveProcedural.h"
#include "Sound/SoundClass.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDUISettings.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UObject/ConstructorHelpers.h"

UPDRaidHUDWidget::UPDRaidHUDWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Game;
	GameMouseCaptureMode = EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown;
	AmmoGradeColors = { FLinearColor::White, FLinearColor(.26f,.65f,1.f), FLinearColor(.6f,.27f,1.f), FLinearColor(1.f,.75f,.04f), FLinearColor(1.f,.06f,.06f) };
	static ConstructorHelpers::FObjectFinder<UStringTable> Table(TEXT("/Game/PADO/UI/Localization/ST_RaidHUD.ST_RaidHUD"));
	TextTable = Table.Object;
	static ConstructorHelpers::FObjectFinder<UFontFace> DefaultFace(TEXT("/Engine/EngineFonts/Faces/RobotoRegular.RobotoRegular"));
	DefaultFontFace = DefaultFace.Object;
	static ConstructorHelpers::FObjectFinder<UFontFace> Fallback(TEXT("/Engine/EngineFonts/Faces/DroidSansFallback.DroidSansFallback"));
	FallbackFontFace = Fallback.Object;
}

TSharedRef<SWidget> UPDRaidHUDWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget) WidgetTree->RootWidget = WidgetTree->ConstructWidget<UCanvasPanel>();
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
		PromptSlot->SetAlignment(FVector2D(.5f, 1.f));
		PromptSlot->SetZOrder(20);
		LootPrompt->SetVisibility(ESlateVisibility::Collapsed);
	}
	return Super::RebuildWidget();
}

void UPDRaidHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 카메라 방위와 전환 애니메이션은 매 프레임 달라져 Slate 페인트 캐시에 남기지 않는다.
	ForceVolatile(true);
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (!RuntimeFont && DefaultFontFace)
	{
		// 기본 고딕체에 없는 한글·동료 이름은 엔진 대체 글꼴이 그린다.
		TSharedRef<FCompositeFont> Composite = MakeShared<FCompositeFont>();
		FTypefaceEntry& Main = Composite->DefaultTypeface.Fonts.AddDefaulted_GetRef();
		Main.Name = TEXT("Regular");
		Main.Font = FFontData(DefaultFontFace.Get());
		if (FallbackFontFace)
		{
			FTypefaceEntry& Spare = Composite->FallbackTypeface.Typeface.Fonts.AddDefaulted_GetRef();
			Spare.Name = TEXT("Regular");
			Spare.Font = FFontData(FallbackFontFace.Get());
		}
		RuntimeFont = Composite;
	}
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>()) ViewModel = UI->FindOrCreateViewModel<UPDRaidHUDViewModel>();
	}
	if (ViewModel)
	{
		ViewModel->Refresh();
		HitFeedbackHandle = ViewModel->OnConfirmedHit.AddUObject(this, &ThisClass::HandleConfirmedHit);
		DisplayedWeapon = ViewModel->SelectedWeapon == 1 ? 1 : 0;
		for (int32 I = 0; I < 2; ++I) WeaponBlend[I] = DisplayedWeapon == I ? 1.f : 0.f;
	}
}

void UPDRaidHUDWidget::NativeTick(const FGeometry& Geometry, float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);
	RefreshLootPrompt(Geometry);
	if (!ViewModel) return;
	ViewModel->AdvanceUI(DeltaSeconds);
	RefreshRemaining -= DeltaSeconds;
	if (RefreshRemaining <= 0.f)
	{
		ViewModel->Refresh();
		RefreshRemaining = .1f;
	}
	ViewModel->RefreshTimedAction();
	ViewModel->RefreshExtraction();
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (const auto* UI = Player->GetSubsystem<UPDUISubsystem>(); UI && UI->IsWindowOpen()) ViewModel->CancelLists();
	}
	if (ViewModel->SelectedWeapon != INDEX_NONE) DisplayedWeapon = ViewModel->SelectedWeapon;
	for (int32 I = 0; I < 2; ++I)
	{
		WeaponBlend[I] = FMath::FInterpConstantTo(WeaponBlend[I], DisplayedWeapon == I ? 1.f : 0.f,
			DeltaSeconds, 1.f / FMath::Max(.01f, WeaponSwapSeconds));
	}
}

void UPDRaidHUDWidget::NativeDestruct()
{
	HideLootPrompt();
	if (ViewModel) ViewModel->OnConfirmedHit.Remove(HitFeedbackHandle);
	HitFeedbackHandle.Reset();
	Super::NativeDestruct();
}

void UPDRaidHUDWidget::HandleConfirmedHit()
{
	if (!ViewModel || HitSoundVolume <= 0.f) return;
	const EPDHitMarkerKind Kind = ViewModel->HitMarkerKind;
	USoundBase* Sound = Kind == EPDHitMarkerKind::Head && HeadshotSound ? HeadshotSound.Get()
		: Kind == EPDHitMarkerKind::Blocked && BlockedSound ? BlockedSound.Get() : HitSound.Get();
	if (!Sound)
	{
		// 임시 명중음: 직접 합성한다(외부 자산 없음). 관통은 둔탁, 막힘은 높은 "팅", 머리는 묵직하게. 실제 사운드 자산으로 교체할 수 있다.
		struct FTone { float Frequency; float Low; float Decay; float Seconds; float Gain; };
		const FTone Tone = Kind == EPDHitMarkerKind::Blocked ? FTone{2800.f, 0.f, 32.f, .12f, 11000.f}
			: Kind == EPDHitMarkerKind::Head ? FTone{360.f, 180.f, 60.f, .09f, 20000.f}
			: FTone{520.f, 260.f, 120.f, .05f, 16000.f};
		auto* Click = NewObject<USoundWaveProcedural>(this);
		constexpr int32 Rate = 48000;
		const int32 Samples = FMath::RoundToInt(Tone.Seconds * Rate);
		Click->SetSampleRate(Rate);
		Click->NumChannels = 1;
		Click->Duration = float(Samples) / Rate;
		Click->bLooping = false;
		const auto* Category = GetDefault<UPDAudioSettings>()->VolumeSoundClasses.Find(EPDVolumeCategory::UI);
		if (Category) Click->SoundClassObject = Category->LoadSynchronous();
		TArray<int16> PCM;
		PCM.SetNumUninitialized(Samples);
		for (int32 I = 0; I < Samples; ++I)
		{
			const float T = float(I) / Rate;
			const float Envelope = FMath::Min(T / .002f, 1.f) * FMath::Exp(-T * Tone.Decay) * (1.f - float(I) / Samples);
			const float Wave = FMath::Sin(2.f * PI * Tone.Frequency * T) + .6f * FMath::Sin(2.f * PI * Tone.Low * T);
			PCM[I] = int16(FMath::Clamp(Wave * Envelope * Tone.Gain, -32000.f, 32000.f));
		}
		Click->QueueAudio(reinterpret_cast<const uint8*>(PCM.GetData()), PCM.Num() * sizeof(int16));
		Sound = Click;
	}
	UGameplayStatics::PlaySound2D(this, Sound, HitSoundVolume);
}

FSlateFontInfo UPDRaidHUDWidget::ResolveFont(const UPDUITheme& Theme) const
{
	if (HUDFont.FontObject || HUDFont.CompositeFont) return HUDFont;
	if (Theme.BodyFont.FontObject || Theme.BodyFont.CompositeFont) return Theme.BodyFont;
	if (RuntimeFont) return FSlateFontInfo(RuntimeFont, 16.f);
	return Theme.BodyFont.FontObject ? Theme.BodyFont : FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 16);
}

float UPDRaidHUDWidget::GetHUDScale()
{
	// UI 크기 설정은 Slate 배율을 바꾸지만 이 HUD는 화면 크기에서 배율을 다시 구해 상쇄되므로 직접 곱한다.
	const UPDGameUserSettings* UserSettings = UPDGameUserSettings::Get();
	return GetDefault<UPDUISettings>()->RaidHUDScale * (UserSettings ? UserSettings->GetUIScale() : 1.f);
}

int32 UPDRaidHUDWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const int32 BaseLayer = Super::NativePaint(Args, Geometry, CullingRect, Out, LayerId, Style, bParentEnabled);
	const APDRaidGameState* State = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	if (!ViewModel || !GetWorld() || !GetWorld()->IsGameWorld()) return BaseLayer;
	const FName MainMenuMap = GetDefault<UPDUISettings>()->MainMenuMap;
	if (!MainMenuMap.IsNone() && GetWorld()->GetMapName().EndsWith(MainMenuMap.ToString())) return BaseLayer;
	if (State && (!State->HasMatchStarted() || State->HasMatchEnded())) return BaseLayer;
	const UPDUITheme* Theme = UPDUITheme::Resolve(this);
	const FVector2D Size = Geometry.GetLocalSize();
	// 720p 배치를 화면에 맞춘 뒤 HUD 배율을 곱한다. 1080p 기본은 1.5 × 0.73 ≈ 1.1배다.
	const float Scale = FMath::Min(Size.X / 1280.f, Size.Y / 720.f) * GetHUDScale();
	if (Scale <= 0.f) return BaseLayer;
	const FVector2D Bounds = Size / Scale;
	const float Px = 1.f / Scale;
	const int32 Layer = BaseLayer + 1;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	FSlateFontInfo Font = ResolveFont(*Theme);
	Font.OutlineSettings = FFontOutlineSettings(TextOutlineSize, OutlineColor);
	TSharedPtr<FSlateFontMeasure> Measure;
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
	{
		Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	}
	FLinearColor Panel = Theme->Panel;
	Panel.A = .82f;
	const FLinearColor Edge(1.f, 1.f, 1.f, .07f);

	const auto Box = [&](FVector2D Position, FVector2D Extent, FLinearColor Color, const FSlateBrush* Brush = nullptr)
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(Extent * Scale, FSlateLayoutTransform(Position * Scale)),
			Brush ? Brush : White, ESlateDrawEffect::None, Color);
	};
	// 밝은 배경에서도 테두리가 보이도록 가는 선은 어두운 둘레를 먼저 깐다.
	const auto OutlinedBox = [&](FVector2D Position, FVector2D Extent, FLinearColor Color)
	{
		Box(Position - FVector2D(Px), Extent + FVector2D(2.f * Px), OutlineColor);
		Box(Position, Extent, Color);
	};
	const auto PanelBox = [&](FVector2D Position, FVector2D Extent, FLinearColor Color)
	{
		Box(Position, Extent, Color);
		Box(Position, { Extent.X, Px }, Edge);
		Box({ Position.X, Position.Y + Extent.Y - Px }, { Extent.X, Px }, Edge);
		Box(Position, { Px, Extent.Y }, Edge);
		Box({ Position.X + Extent.X - Px, Position.Y }, { Px, Extent.Y }, Edge);
	};
	const auto SizedFont = [&](int32 FontSize)
	{
		FSlateFontInfo Sized = Font;
		Sized.Size = FMath::Max(8, FMath::RoundToInt(FontSize * Scale));
		return Sized;
	};
	const auto TextSize = [&](const FText& Value, int32 FontSize)
	{
		return Measure.IsValid() ? Measure->Measure(Value.ToString(), SizedFont(FontSize)) / Scale : FVector2D(FontSize * .6f * Value.ToString().Len(), FontSize * 1.4f);
	};
	const auto TextWidth = [&](const FText& Value, int32 FontSize) { return TextSize(Value, FontSize).X; };
	const auto Label = [&](FVector2D Position, const FText& Value, int32 FontSize, FLinearColor Color, float MaxWidth = 0.f)
	{
		const FSlateFontInfo Sized = SizedFont(FontSize);
		FText Display = Value;
		if (MaxWidth > 0.f && Measure.IsValid())
		{
			FString String = Value.ToString();
			if (Measure->Measure(String, Sized).X > MaxWidth * Scale)
			{
				do { String.LeftChopInline(1); } while (!String.IsEmpty() && Measure->Measure(String + TEXT("…"), Sized).X > MaxWidth * Scale);
				Display = FText::FromString(String + TEXT("…"));
			}
		}
		if (!TextShadowOffset.IsNearlyZero())
			FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2D(1.f), FSlateLayoutTransform(Position * Scale + TextShadowOffset)),
				Display, Sized, ESlateDrawEffect::None, TextShadowColor);
		FSlateDrawElement::MakeText(Out, Layer + 2, Geometry.ToPaintGeometry(FVector2D(1.f), FSlateLayoutTransform(Position * Scale)),
			Display, Sized, ESlateDrawEffect::None, Color);
	};
	const auto KeyChip = [&](FVector2D Position, const FKey& Key, int32 FontSize)
	{
		PDInputKey::Draw(Out, Layer + 3, Geometry, Position - FVector2D(4.f, 2.f), Key.GetDisplayName(false), FontSize * 1.85f, Scale, Key);
	};
	const auto Triangle = [&](float CenterX, float Top, float Width, float Height, FLinearColor Color)
	{
		// 아래를 가리키는 삼각형을 가로 줄로 쌓아 그린다. 글꼴에 ▼가 없어도 같은 모양이다.
		const int32 Rows = FMath::Max(1, FMath::RoundToInt(Height * Scale));
		const float RowHeight = Height / Rows;
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const float RowWidth = Width * (1.f - float(Row) / Rows);
			Box({ CenterX - RowWidth * .5f, Top + Row * RowHeight }, { RowWidth, RowHeight + Px * .5f }, Color);
		}
	};
	const auto ItemIcon = [&](FVector2D Position, FVector2D Extent, UTexture2D* Icon)
	{
		if (Icon)
		{
			FSlateBrush Brush;
			Brush.SetResourceObject(Icon);
			Brush.DrawAs = ESlateBrushDrawType::Image;
			Box(Position, Extent, FLinearColor::White, &Brush);
		}
	};
	const auto ST = [](FName Key) { return UPDRaidHUDViewModel::Text(Key); };
	const float Bottom = Bounds.Y - 26.f;
	const float Center = Bounds.X * .5f;
	const float MiddleY = Bounds.Y * .5f;

	// 탈출구·공통 남은 시간. 자료가 없으면 이름과 시각을 만들어 넣지 않는다.
	if (State)
	{
		// 제목·탈출구 이름·남은 시간 안내·시각을 한 줄씩 둔다. 숫자 폭이 넓은 글꼴에서도 겹치지 않는다.
		PanelBox({26,26}, {240,126}, Panel);
		Label({42,36}, ST(TEXT("Extraction.Title")), 13, Theme->Muted);
		KeyChip({231,36}, GetDefault<UPDUISettings>()->ExtractionListKey, 12);
		const FPDRaidHUDExtraction* Exit = ViewModel->GetSelectedExtraction();
		Label({42,56}, Exit ? Exit->Name : ST(TEXT("Extraction.UnavailableData")), 18, Theme->Foreground, 208);
		Label({42,84}, ST(TEXT("Time.Remaining")), 11, Theme->Muted, 120);
		if (!ViewModel->SelectedExtraction.IsNone() && (!Exit || !Exit->bAvailable))
		{
			const FText Unavailable = ST(TEXT("Extraction.Unavailable"));
			Label({254.f - TextWidth(Unavailable, 11), 84}, Unavailable, 11, Theme->Negative);
		}
		const int32 Remaining = ViewModel->GetRemainingSeconds();
		Label({42,100}, ViewModel->HasRaidClock() ? FText::FromString(FString::Printf(TEXT("%02d:%02d"), Remaining / 60, Remaining % 60)) : ST(TEXT("Time.Unknown")), 26, Theme->Foreground);
		if (ViewModel->bExtractionListOpen)
		{
			const int32 Count = FMath::Min(6, ViewModel->Extractions.Num());
			const int32 Selected = ViewModel->Extractions.IndexOfByPredicate([this](const auto& P) { return P.Id == ViewModel->SelectedExtraction; });
			const int32 First = FMath::Clamp(Selected - 2, 0, ViewModel->Extractions.Num() - Count);
			PanelBox({26,160}, {265,40.f * Count + 12.f}, Panel);
			for (int32 Row = 0; Row < Count; ++Row)
			{
				const int32 I = First + Row;
				const auto& Point = ViewModel->Extractions[I];
				if (Point.Id == ViewModel->SelectedExtraction) Box({32,166.f + Row * 40}, {253,36}, Theme->Surface);
				Label({42,174.f + Row * 40}, Point.Name, 16, Theme->Foreground, 155);
				if (!Point.bAvailable) Label({210,179.f + Row * 40}, ST(TEXT("Extraction.Unavailable")), 11, Theme->Muted);
			}
		}
	}

	// 카메라 방향에서 15도 간격의 실제 눈금을 이동시킨다. 밝은 하늘에서도 읽히게 가운데를 어둡게 깐다.
	const float Yaw = ViewModel->GetCameraYaw();
	{
		// 양 끝 눈금 숫자(중심에서 약 ±265)까지 진한 바탕 안에 들어오게 넓힌다. 외곽선 없이도 밝은 하늘에서 읽힌다.
		const float StripWidth = 640.f;
		FLinearColor Shade = Theme->Panel;
		Shade.A = .62f;
		FLinearColor Clear = Shade;
		Clear.A = 0.f;
		TArray<FSlateGradientStop> Stops;
		Stops.Emplace(FVector2D(0.f, 0.f), Clear);
		Stops.Emplace(FVector2D(StripWidth * .08f * Scale, 0.f), Shade);
		Stops.Emplace(FVector2D(StripWidth * .92f * Scale, 0.f), Shade);
		Stops.Emplace(FVector2D(StripWidth * Scale, 0.f), Clear);
		FSlateDrawElement::MakeGradient(Out, Layer, Geometry.ToPaintGeometry(FVector2D(StripWidth, 84.f) * Scale,
			FSlateLayoutTransform(FVector2D(Center - StripWidth * .5f, 14.f) * Scale)), MoveTemp(Stops), Orient_Vertical);
	}
	const int32 FirstTick = FMath::FloorToInt(Yaw / 15.f) - 3;
	for (int32 I = FirstTick; I < FirstTick + 8; ++I)
	{
		const float X = Center + (I * 15.f - Yaw) * 4.2f;
		const int32 Degree = (I * 15 % 360 + 360) % 360;
		const bool bMajor = Degree % 45 == 0;
		OutlinedBox({X - 1.f, bMajor ? 32.f : 36.f}, {2.f, bMajor ? 16.f : 10.f}, bMajor ? Theme->Foreground : Theme->Muted);
		FName Cardinal = NAME_None;
		switch (Degree)
		{
		case 0: Cardinal = TEXT("Compass.North"); break;
		case 90: Cardinal = TEXT("Compass.East"); break;
		case 180: Cardinal = TEXT("Compass.South"); break;
		case 270: Cardinal = TEXT("Compass.West"); break;
		default: break;
		}
		if (!Cardinal.IsNone()) Label({X - TextWidth(ST(Cardinal), 15) * .5f, 52.f}, ST(Cardinal), 15, Theme->Accent);
		else Label({X - TextWidth(FText::AsNumber(Degree), 13) * .5f, 52.f}, FText::AsNumber(Degree), 13, Theme->Foreground);
	}
	Triangle(Center, 15.f, 16.f, 11.f, OutlineColor);
	Triangle(Center, 16.f, 12.f, 8.f, Theme->Accent);
	const FText Heading = FText::AsNumber(FMath::RoundToInt(Yaw) % 360);
	Label({Center - TextWidth(Heading, 14) * .5f,78}, Heading, 14, Theme->Foreground);

	// 지도 핑: 찍은 사람 색·이니셜과 대략 거리. 방위 표시줄 범위를 벗어나면 끝에 붙인다.
	if (const APDMapPingState* PingState = APDMapPingState::Find(GetWorld()))
	{
		// 끝 눈금 숫자 안쪽(어두운 바탕 안)까지만 움직인다.
		constexpr float CompassPingReach = 250.f;
		TArray<FPDMapPing> Pings;
		PingState->GetCurrentPings(Pings);
		FVector ViewLocation = FVector::ZeroVector;
		FRotator ViewRotation = FRotator::ZeroRotator;
		if (const APlayerController* Controller = GetOwningPlayer()) Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
		for (const FPDMapPing& Ping : Pings)
		{
			float Offset = 0.f;
			float Meters = 0.f;
			PDMapUI::BearingTo(ViewLocation, Yaw, Ping.Location, Offset, Meters);
			const float X = Center + FMath::Clamp(Offset * 4.2f, -CompassPingReach, CompassPingReach);
			const FLinearColor Color = PDMapUI::PingColor(GetWorld(), Ping.Owner);
			OutlinedBox({X - 7.f, 15.f}, {14.f, 14.f}, Color);
			const FText Initial = PDMapUI::Initial(Ping.Owner);
			Label({X - TextWidth(Initial, 10) * .5f, 15.f}, Initial, 10, Theme->Foreground);
			Label({X + 10.f, 15.f}, PDMapUI::DistanceText(Meters), 10, Color);
		}
	}

	// 임시 조준점. 2단위 굵기에 어두운 둘레를 둔다.
	OutlinedBox({Center - 12.f, MiddleY - 1.f}, {7.f, 2.f}, Theme->Foreground);
	OutlinedBox({Center + 5.f, MiddleY - 1.f}, {7.f, 2.f}, Theme->Foreground);
	OutlinedBox({Center - 1.f, MiddleY - 12.f}, {2.f, 7.f}, Theme->Foreground);
	OutlinedBox({Center - 1.f, MiddleY + 5.f}, {2.f, 7.f}, Theme->Foreground);

	// 동료 목록은 이름·체력·생명 상태를 표시한다. 기절하면 기절 체력을 빨간 막대로 바꾼다.
	for (int32 I = 0; State && I < FMath::Min(3, ViewModel->Members.Num()); ++I)
	{
		const auto& Member = ViewModel->Members[I];
		const float Y = Bottom - 78.f - (FMath::Min(3, ViewModel->Members.Num()) - I) * 61.f;
		PanelBox({26,Y}, {250,53}, Panel);
		Label({39,Y+7}, Member.Name, 14, Theme->Foreground, 115);
		const bool bDowned = Member.Status == EPDRaidHUDMemberStatus::Downed;
		if (bDowned && Member.bBeingRevived)
		{
			FLinearColor Chip = Theme->Accent;
			Chip.A = .3f;
			Box({160,Y+7}, {98,18}, Chip);
			Label({166,Y+8}, ST(TEXT("Member.Reviving")), 11, Theme->Foreground);
		}
		else
		{
			FName StatusKey = TEXT("Member.Unknown");
			switch (Member.Status)
			{
			case EPDRaidHUDMemberStatus::Alive: StatusKey = TEXT("Member.Alive"); break;
			case EPDRaidHUDMemberStatus::Downed: StatusKey = TEXT("Member.Downed"); break;
			case EPDRaidHUDMemberStatus::Dead: StatusKey = TEXT("Member.Dead"); break;
			case EPDRaidHUDMemberStatus::Extracted: StatusKey = TEXT("Member.Extracted"); break;
			case EPDRaidHUDMemberStatus::Disconnected: StatusKey = TEXT("Member.Disconnected"); break;
			case EPDRaidHUDMemberStatus::Extracting: StatusKey = TEXT("Member.Extracting"); break;
			case EPDRaidHUDMemberStatus::Left: StatusKey = TEXT("Member.Left"); break;
			default: break;
			}
			// 기절한 동료는 소생받지 못하면 사망까지 남은 초를 함께 보인다.
			const FText Status = bDowned && Member.DownedSeconds >= 0.f
				? FText::Format(ST(TEXT("Member.DownedSeconds")), FText::AsNumber(FMath::CeilToInt(Member.DownedSeconds)))
				: ST(StatusKey);
			Label({163,Y+9}, Status, 12, bDowned ? Theme->Negative : Member.Status == EPDRaidHUDMemberStatus::Extracting ? Theme->Accent : Theme->Muted, 100);
		}
		Box({39,Y+38}, {224,5}, Theme->Surface);
		if ((Member.Status == EPDRaidHUDMemberStatus::Alive || Member.Status == EPDRaidHUDMemberStatus::Extracting) && Member.MaxHealth > 0.f)
			Box({39,Y+38}, {224 * FMath::Clamp(Member.Health / Member.MaxHealth, 0.f, 1.f),5}, Theme->Foreground);
		else if (bDowned && Member.MaxDownedHealth > 0.f)
			Box({39,Y+38}, {224 * FMath::Clamp(Member.DownedHealth / Member.MaxDownedHealth, 0.f, 1.f),5}, Theme->Negative);
	}
	PanelBox({26,Bottom-70}, {280,70}, Panel);
	if (ViewModel->bDowned)
	{
		Label({40,Bottom-58}, ST(TEXT("Health.Downed")), 14, Theme->Negative);
		// 소생 중이면 감소가 멈춘다. 아니면 소생받지 못했을 때 사망까지 남은 초를 보인다.
		if (ViewModel->bBeingRevived) Label({40,Bottom-37}, ST(TEXT("Member.Reviving")), 11, Theme->Accent);
		else if (ViewModel->DownedSeconds >= 0.f)
			Label({40,Bottom-37}, FText::Format(ST(TEXT("Health.DownedWait")), FText::AsNumber(FMath::CeilToInt(ViewModel->DownedSeconds))), 11, Theme->Foreground);
		Label({165,Bottom-59}, FText::Format(ST(TEXT("Health.Format")), FText::AsNumber(FMath::CeilToInt(ViewModel->DownedHealth)), FText::AsNumber(FMath::CeilToInt(ViewModel->MaxDownedHealth))), 17, Theme->Foreground);
		Box({40,Bottom-22}, {252,8}, Theme->Surface);
		if (ViewModel->MaxDownedHealth > 0.f) Box({40,Bottom-22}, {252 * FMath::Clamp(ViewModel->DownedHealth / ViewModel->MaxDownedHealth, 0.f, 1.f),8}, Theme->Negative);
	}
	else
	{
		Label({40,Bottom-58}, ST(TEXT("Health.Self")), 14, Theme->Foreground);
		Label({165,Bottom-59}, ViewModel->MaxHealth > 0 ? FText::Format(ST(TEXT("Health.Format")), FText::AsNumber(FMath::CeilToInt(ViewModel->Health)), FText::AsNumber(FMath::CeilToInt(ViewModel->MaxHealth))) : ST(TEXT("Value.Unknown")), 17, Theme->Foreground);
		Box({40,Bottom-22}, {252,8}, Theme->Surface);
		if (ViewModel->MaxHealth > 0.f) Box({40,Bottom-22}, {252 * FMath::Clamp(ViewModel->Health / ViewModel->MaxHealth, 0.f, 1.f),8}, Theme->Accent);
	}

	// 무기 번호는 장착칸을 따라간다. 선택 상태의 복제만 애니메이션 목표로 삼는다.
	const float Right = Bounds.X - 26.f;
	constexpr float WeaponWidth = 250.f;
	constexpr float WeaponHeight = 88.f;
	for (int32 I = 0; I < 2; ++I)
	{
		const float Blend = FMath::SmoothStep(0.f,1.f,WeaponBlend[I]);
		const float Width = FMath::Lerp(174.f,WeaponWidth,Blend);
		const float Height = FMath::Lerp(55.f,WeaponHeight,Blend);
		const float Y = FMath::Lerp(Bottom-154.f,Bottom-WeaponHeight,Blend);
		PanelBox({Right-Width,Y}, {Width,Height}, FMath::Lerp(Panel,Theme->Surface,Blend));
		PDInputKey::Draw(Out, Layer + 3, Geometry, {Right-Width+7,Y+5}, FText::AsNumber(I+1), 22.f, Scale);
		if (ViewModel->Weapons.IsValidIndex(I))
		{
			const auto& Weapon = ViewModel->Weapons[I];
			ItemIcon({Right-Width+42,Y+6}, {Width-65,Height-31}, Weapon.Icon);
			if (!Weapon.Icon && EmptyWeaponIcon.GetResourceObject()) Box({Right-Width+42,Y+6}, {Width-65,Height-31}, Theme->Foreground, &EmptyWeaponIcon);
			else if (!Weapon.Icon && Weapon.ItemId.IsValid())
			{
				// 아이템에 아이콘이 없을 때만 임시 권총 윤곽을 사용한다.
				const float GunScale = FMath::Lerp(.8f,1.2f,Blend);
				const FVector2D Origin(Right-Width+Width*.4f,Y+12);
				Box(Origin, {65*GunScale,10*GunScale}, Theme->Foreground);
				Box(Origin+FVector2D(3,10)*GunScale, {12*GunScale,20*GunScale}, Theme->Foreground);
				Box(Origin+FVector2D(21,10)*GunScale, {3*GunScale,10*GunScale}, Theme->Muted);
				Box(Origin+FVector2D(15,18)*GunScale, {10*GunScale,3*GunScale}, Theme->Muted);
			}
			Label({Right-Width+20,Y+Height-24}, Weapon.ItemId.IsValid() ? Weapon.Name : ST(TEXT("Weapon.Empty")), 13, Theme->Foreground, Width-35);
		}
	}

	// 퀵슬롯은 선택된 무기 칸과 높이가 같은 정사각형이다. 무기 칸 왼쪽에 간격을 두고 오른쪽 끝을 맞춘다.
	constexpr float QuickSize = WeaponHeight;
	constexpr float QuickGap = 6.f;
	constexpr float WeaponGap = 8.f;
	const float QuickRight = Right - WeaponWidth - WeaponGap;
	const float QuickX = QuickRight - 4.f * QuickSize - 3.f * QuickGap;

	// 탄약은 퀵슬롯 바로 위 바탕 패널에 둔다. 오른쪽 끝을 퀵슬롯에 맞추고 글자 폭만큼 왼쪽으로 늘어난다.
	constexpr float AmmoPanelHeight = 60.f;
	constexpr float AmmoPanelTop = QuickSize + WeaponGap + AmmoPanelHeight;
	if (ViewModel->bHasMagazine)
	{
		const FText AmmoCount = FText::Format(ST(TEXT("Ammo.Count")), FText::AsNumber(ViewModel->LoadedAmmo), FText::AsNumber(ViewModel->ReserveAmmo));
		const float ExtraKeyWidth = FMath::Max(0.f, float(PDInputKey::Measure(GetDefault<UPDUISettings>()->AmmoListKey, 22.2f).X) - 22.2f);
		const float AmmoWidth = FMath::Max(190.f, 69.f + ExtraKeyWidth + TextWidth(AmmoCount, 26));
		const float AmmoLeft = QuickRight - AmmoWidth;
		const float AmmoTop = Bottom - AmmoPanelTop;
		PanelBox({AmmoLeft,AmmoTop}, {AmmoWidth, AmmoPanelHeight}, Panel);
		KeyChip({AmmoLeft+9,AmmoTop+21}, GetDefault<UPDUISettings>()->AmmoListKey, 12);
		if (BulletIcon.GetResourceObject()) Box({AmmoLeft+31+ExtraKeyWidth,AmmoTop+10}, {12,28}, Theme->Foreground, &BulletIcon);
		else { OutlinedBox({AmmoLeft+34+ExtraKeyWidth,AmmoTop+13}, {7,19}, Theme->Foreground); Box({AmmoLeft+33+ExtraKeyWidth,AmmoTop+33}, {9,6}, Theme->Muted); }
		Label({AmmoLeft+57+ExtraKeyWidth,AmmoTop+6}, AmmoCount, 26, Theme->Foreground);
		if (ViewModel->bReloading) Label({AmmoLeft+12,AmmoTop+43}, ST(TEXT("Ammo.Reloading")), 11, Theme->Muted);
	}
	for (int32 I = 0; I < 4; ++I)
	{
		const float X = QuickX + I * (QuickSize + QuickGap);
		const float Y = Bottom - QuickSize;
		PanelBox({X,Y}, {QuickSize,QuickSize}, ViewModel->SelectedQuickslot == I ? Theme->Surface : Panel);
		if (ViewModel->SelectedQuickslot == I) Box({X,Bottom-3}, {QuickSize,3}, Theme->Accent);
		// 키 재지정을 따르는 실제 퀵슬롯 키 이름이다. 아이콘은 가운데, 개수는 오른쪽 아래다.
		PDInputKey::Draw(Out, Layer + 3, Geometry, {X+7,Y+5}, PDInventoryUI::GetQuickslotKeyText(I, this), 22.f, Scale, PDInventoryUI::GetQuickslotKey(I, this));
		if (ViewModel->Quickslots.IsValidIndex(I))
		{
			const auto& Item = ViewModel->Quickslots[I];
			ItemIcon({X+18,Y+20}, {52,52}, Item.Icon);
			if (!Item.Icon) Label({X+8,Y+36}, ST(Item.ItemId.IsValid() ? TEXT("Quick.Item") : TEXT("Quick.Empty")), 12, Theme->Foreground, QuickSize-16);
			if (Item.ItemId.IsValid())
			{
				const FText Count = FText::AsNumber(Item.Count);
				Label({X+QuickSize-8-TextWidth(Count, 13),Y+QuickSize-22}, Count, 13, Theme->Foreground);
			}
		}
	}
	if (ViewModel->bAmmoListOpen)
	{
		// 목록은 탄약 패널 위로 띄워 탄약 수를 가리지 않는다. 항목이 늘면 위로만 커진다.
		const int32 Count = FMath::Min(5, ViewModel->AmmoChoices.Num());
		const int32 Candidate = ViewModel->AmmoChoices.IndexOfByPredicate([this](const auto& C) { return C.ItemId == ViewModel->CandidateAmmo; });
		const int32 First = FMath::Clamp(Candidate - 2, 0, ViewModel->AmmoChoices.Num() - Count);
		const float MenuHeight = Count * 35.f + 60.f;
		const float MenuY = Bottom - AmmoPanelTop - WeaponGap - MenuHeight;
		const float ListX = QuickRight - 255.f;
		PanelBox({ListX,MenuY}, {255,MenuHeight}, Panel);
		Label({ListX+12,MenuY+8}, ST(TEXT("Ammo.Title")), 13, Theme->Muted);
		for (int32 Row = 0; Row < Count; ++Row)
		{
			const int32 I = First + Row;
			const auto& Choice = ViewModel->AmmoChoices[I];
			const float Y = MenuY+34.f+Row*35.f;
			if (Choice.ItemId == ViewModel->CandidateAmmo) Box({ListX+6,Y-2}, {243,32}, Theme->Surface);
			const int32* Grade = GetDefault<UPDUISettings>()->AmmoGradeIndices.Find(Choice.ItemId);
			// 현재 카탈로그의 Rifle.Advanced는 고급탄이다. 신규 탄종은 명시적인 등급 매핑을 쓴다.
			const int32 Rank = Grade ? *Grade : (Choice.ItemId.GetTagName() == TEXT("Item.Id.Ammo.Rifle.Advanced") ? 3 : 0);
			const FLinearColor Color = AmmoGradeColors.IsValidIndex(Rank) ? AmmoGradeColors[Rank] : FLinearColor::White;
			Label({ListX+14,Y+3}, Choice.Name, 15, Color, Choice.ItemId == ViewModel->LoadedAmmoId ? 128 : 175);
			if (Choice.ItemId == ViewModel->LoadedAmmoId) Label({ListX+144,Y+5}, ST(TEXT("Ammo.Loaded")), 11, Theme->Muted);
			Label({ListX+205,Y+4}, FText::AsNumber(Choice.Count), 13, Theme->Foreground);
		}
		Label({ListX+12,MenuY+38.f+Count*35.f}, FText::Format(ST(TEXT("Ammo.Hint")), GetDefault<UPDUISettings>()->AmmoListKey.GetDisplayName(false)), 11, Theme->Muted);
	}

	// 회복·소생·아이템 사용·재장전 진행. 기절 중에는 손을 쓰지 못하므로 소생받는 진행만 그린다.
	if (ViewModel->bTimedAction && (!ViewModel->bDowned || ViewModel->bTimedActionIsBeingRevived) && ViewModel->TimedActionDuration > 0.f)
	{
		constexpr float GaugeWidth = 280.f;
		const float Y = MiddleY + 46.f;
		const float Left = Center - GaugeWidth * .5f;
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 1;
		Format.MaximumFractionalDigits = 1;
		const FText Seconds = FText::Format(ST(TEXT("Gauge.Seconds")), FText::AsNumber(ViewModel->TimedActionRemaining, &Format));
		const float SecondsWidth = TextWidth(Seconds, 13);
		PanelBox({Left,Y}, {GaugeWidth,46.f}, Panel);
		Label({Left+12,Y+6}, ViewModel->TimedActionLabel, 13, Theme->Foreground, GaugeWidth - 32.f - SecondsWidth);
		Label({Left+GaugeWidth-12-SecondsWidth,Y+6}, Seconds, 13, Theme->Muted);
		Box({Left+12,Y+30}, {GaugeWidth-24,5}, Theme->Surface);
		Box({Left+12,Y+30}, {(GaugeWidth-24) * FMath::Clamp(1.f - ViewModel->TimedActionRemaining / ViewModel->TimedActionDuration, 0.f, 1.f),5}, Theme->Accent);
	}
 else if (ViewModel->bShowRevivePrompt && !ViewModel->bDowned)
 {
  constexpr float IconHeight = 28.f;
  const float Y = MiddleY + 46.f;
  const FText Hint = FText::Format(ST(TEXT("Hint.ReviveHold")), ViewModel->ReviveTargetName);
  const float KeyWidth = PDInputKey::Measure(ViewModel->ReviveInteractKey, IconHeight).X;
  const float Total = KeyWidth + 10.f + TextWidth(Hint, 13);
  const float X = Center - Total * .5f;
  PanelBox({X-12.f,Y}, {Total+24.f,36.f}, Panel);
  PDInputKey::Draw(Out, Layer+3, Geometry, {X,Y+4.f}, ViewModel->ReviveInteractKey.GetDisplayName(false), IconHeight, Scale, ViewModel->ReviveInteractKey);
  Label({X+KeyWidth+10.f,Y+8.f}, Hint, 13, Theme->Foreground);
 }

	// 동료에게도 쓸 수 있는 아이템을 들면 게이지 자리에 자신·동료 사용 키를 안내한다. 사용을 시작하면 게이지가 대신한다.
	else if (ViewModel->bShowUseHints && !ViewModel->bDowned)
	{
		constexpr int32 KeyFontSize = 12;
		constexpr int32 HintFontSize = 15;
		constexpr float IconSize = 32.f;
		constexpr float ChipGap = 10.f;
		constexpr float HintGap = 30.f;
		const float Y = MiddleY + 46.f;
		const auto KeyLabel = [&](const FKey& Key)
		{
			if (Key == EKeys::LeftMouseButton) return ST(TEXT("Key.LeftMouse"));
			if (Key == EKeys::RightMouseButton) return ST(TEXT("Key.RightMouse"));
			return Key.GetDisplayName(false);
		};
		// 아이콘을 지정한 키는 아이콘, 아니면 키 칸(KeyChip과 같은 폭)이다.
		const auto ChipWidth = [&](const FKey& Key)
		{
			return KeyIcons.Contains(Key) ? IconSize : PDInputKey::Measure(Key, IconSize).X;
		};
		const TPair<FKey, FText> Hints[] = {
			{ ViewModel->SelfUseKey, ST(TEXT("Hint.UseSelf")) },
			{ ViewModel->TeammateUseKey, ST(TEXT("Hint.UseTeammate")) } };
		float Total = HintGap * (UE_ARRAY_COUNT(Hints) - 1);
		for (const auto& Hint : Hints) Total += ChipWidth(Hint.Key) + ChipGap + TextWidth(Hint.Value, HintFontSize);
		float X = Center - Total * .5f;
		PanelBox({X - 14.f, Y}, {Total + 28.f, 42.f}, Panel);
		for (const auto& Hint : Hints)
		{
			if (const FSlateBrush* Icon = KeyIcons.Find(Hint.Key)) Box({X, Y + 5.f}, {IconSize, IconSize}, Theme->Foreground, Icon);
			else PDInputKey::Draw(Out, Layer + 3, Geometry, {X, Y + 5.f}, KeyLabel(Hint.Key), IconSize, Scale, Hint.Key);
			X += ChipWidth(Hint.Key) + ChipGap;
			Label({X, Y + 10.f}, Hint.Value, HintFontSize, Theme->Foreground);
			X += TextWidth(Hint.Value, HintFontSize) + HintGap;
		}
	}
	// 탈출 대기(S15). 회복·재장전 게이지 자리 바로 아래에 고정해 둘이 함께 떠도 겹치지 않는다.
	if (ViewModel->bExtracting && ViewModel->ExtractionDuration > 0.f)
	{
		constexpr float PanelWidth = 280.f;
		const float Y = MiddleY + 100.f;
		const float Left = Center - PanelWidth * .5f;
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 1;
		Format.MaximumFractionalDigits = 1;
		const FText Countdown = ViewModel->ExtractionRemaining > 0.f
			? FText::Format(ST(TEXT("Extraction.Countdown")), FText::AsNumber(ViewModel->ExtractionRemaining, &Format))
			: ST(TEXT("Extraction.Finishing"));
		PanelBox({Left,Y}, {PanelWidth,46.f}, Panel);
		Label({Center - TextWidth(Countdown, 15) * .5f,Y+5}, Countdown, 15, Theme->Foreground);
		Box({Left+12,Y+31}, {PanelWidth-24,5}, Theme->Surface);
		Box({Left+12,Y+31}, {(PanelWidth-24) * FMath::Clamp(1.f - ViewModel->ExtractionRemaining / ViewModel->ExtractionDuration, 0.f, 1.f),5}, Theme->Positive);
	}
	if (!ViewModel->Notice.IsEmpty())
	{
		const float NoticeWidth = TextWidth(ViewModel->Notice, 14);
		PanelBox({Center - NoticeWidth * .5f - 12.f, MiddleY + 154.f}, {NoticeWidth + 24.f, 30.f}, Panel);
		Label({Center - NoticeWidth * .5f, MiddleY + 159.f}, ViewModel->Notice, 14, Theme->Foreground);
	}
	const auto MarkerColor = [this](EPDHitMarkerKind Kind)
	{
		return Kind == EPDHitMarkerKind::Head ? HeadshotMarkerColor : Kind == EPDHitMarkerKind::Blocked ? BlockedMarkerColor : HitMarkerColor;
	};
	if (ViewModel->HitFeedbackRemaining > 0.f)
	{
		// 색이 아니라 모양과 움직임으로 구분한다(기획 15번 5-4). 밝은 배경에서도 보이게 어두운 둘레를 먼저 깐다.
		const EPDHitMarkerKind Kind = ViewModel->HitMarkerKind;
		const float Progress = 1.f - ViewModel->HitFeedbackRemaining / UPDRaidHUDViewModel::GetHitMarkerSeconds(Kind);
		FLinearColor Color = MarkerColor(Kind);
		Color.A *= FMath::Min(1.f, ViewModel->HitFeedbackRemaining / .06f);
		const auto Stroke = [&](FVector2D From, FVector2D To, float Thickness)
		{
			TArray<FVector2D> Points = { From * Scale, To * Scale };
			FSlateDrawElement::MakeLines(Out, Layer + 3, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None,
				FLinearColor(0.f, 0.f, 0.f, Color.A), true, Thickness + 2.f);
			FSlateDrawElement::MakeLines(Out, Layer + 4, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None,
				Color, true, Thickness);
		};
		if (Kind == EPDHitMarkerKind::Blocked)
		{
			// 막힘: 속이 빈 마름모. 커지지 않고 그대로 남는다.
			constexpr float Radius = 10.f;
			const FVector2D Corners[] = { {Center, MiddleY - Radius}, {Center + Radius, MiddleY}, {Center, MiddleY + Radius}, {Center - Radius, MiddleY} };
			for (int32 I = 0; I < 4; ++I) Stroke(Corners[I], Corners[(I + 1) % 4], 1.5f);
		}
		else
		{
			// 관통: 짧게 커졌다 사라지는 X. 머리: 더 굵고 더 크게 튀는 X.
			const bool bHead = Kind == EPDHitMarkerKind::Head;
			const float Pop = 1.f + (bHead ? .45f : .25f) * FMath::Sin(PI * FMath::Clamp(Progress, 0.f, 1.f));
			const float Inner = 6.f * Pop;
			const float Outer = (bHead ? 15.f : 12.f) * Pop;
			for (int32 X : { -1, 1 }) for (int32 Y : { -1, 1 })
				Stroke({Center + X * Inner, MiddleY + Y * Inner}, {Center + X * Outer, MiddleY + Y * Outer}, bHead ? 3.f : 1.5f);
		}
	}
	if (APlayerController* Owner = GetOwningPlayer(); Owner && !ViewModel->DamageNumbers.IsEmpty())
	{
		// 피해 숫자: 서버가 확정한 내 명중 피해만, 맞은 자리 위로 떠오르며 사라진다. 색·크기는 히트마커 결과를 따른다.
		FNumberFormattingOptions OneDecimal;
		OneDecimal.MinimumFractionalDigits = 1;
		OneDecimal.MaximumFractionalDigits = 1;
		for (const UPDRaidHUDViewModel::FDamageNumber& Number : ViewModel->DamageNumbers)
		{
			FVector2D ScreenPosition;
			if (!UGameplayStatics::ProjectWorldToScreen(Owner, Number.WorldLocation, ScreenPosition)) continue;
			FVector2D LocalPosition;
			USlateBlueprintLibrary::ScreenToWidgetLocal(GetWorld(), Geometry, ScreenPosition, LocalPosition);
			const float Age = 1.f - Number.Remaining / UPDRaidHUDViewModel::DamageNumberSeconds;
			FLinearColor Color = MarkerColor(Number.Kind);
			Color.A *= FMath::Clamp(Number.Remaining / .25f, 0.f, 1.f);
			const int32 FontSize = Number.Kind == EPDHitMarkerKind::Head ? 20 : Number.Kind == EPDHitMarkerKind::Blocked ? 14 : 16;
			const FText Value = FText::AsNumber(Number.Damage, &OneDecimal);
			const FVector2D Extent = TextSize(Value, FontSize);
			Label(LocalPosition / Scale - FVector2D(Extent.X * .5f, Extent.Y + 18.f * Age), Value, FontSize, Color);
		}
	}
	return Layer+4;
}
