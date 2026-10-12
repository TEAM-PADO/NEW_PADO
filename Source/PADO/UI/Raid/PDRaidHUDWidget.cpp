#include "UI/Raid/PDRaidHUDWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/LocalPlayer.h"
#include "Internationalization/StringTable.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDUITheme.h"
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
}

TSharedRef<SWidget> UPDRaidHUDWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget) WidgetTree->RootWidget = WidgetTree->ConstructWidget<UCanvasPanel>();
	return Super::RebuildWidget();
}

void UPDRaidHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 카메라 방위와 전환 애니메이션은 매 프레임 달라져 Slate 페인트 캐시에 남기지 않는다.
	ForceVolatile(true);
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UPDUISubsystem* UI = Player->GetSubsystem<UPDUISubsystem>()) ViewModel = UI->FindOrCreateViewModel<UPDRaidHUDViewModel>();
	}
	if (ViewModel)
	{
		ViewModel->Refresh();
		DisplayedWeapon = ViewModel->SelectedWeapon == 1 ? 1 : 0;
		for (int32 I = 0; I < 2; ++I) WeaponBlend[I] = DisplayedWeapon == I ? 1.f : 0.f;
	}
}

void UPDRaidHUDWidget::NativeTick(const FGeometry& Geometry, float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);
	if (!ViewModel) return;
	ViewModel->AdvanceUI(DeltaSeconds);
	RefreshRemaining -= DeltaSeconds;
	if (RefreshRemaining <= 0.f)
	{
		ViewModel->Refresh();
		RefreshRemaining = .1f;
	}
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
	const float Scale = FMath::Min(Size.X / 1280.f, Size.Y / 720.f);
	if (Scale <= 0.f) return BaseLayer;
	const FVector2D Bounds = Size / Scale;
	const int32 Layer = BaseLayer + 1;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	FSlateFontInfo Font = Theme->BodyFont.FontObject ? Theme->BodyFont : FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 16);
	const auto Box = [&](FVector2D Position, FVector2D Extent, FLinearColor Color, const FSlateBrush* Brush = nullptr)
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(Extent * Scale, FSlateLayoutTransform(Position * Scale)),
			Brush ? Brush : White, ESlateDrawEffect::None, Color);
	};
	const auto Label = [&](FVector2D Position, const FText& Value, int32 FontSize, FLinearColor Color, float MaxWidth = 0.f)
	{
		FSlateFontInfo SizedFont = Font;
		SizedFont.Size = FMath::Max(10, FMath::RoundToInt(FontSize * Scale));
		FText Display = Value;
		if (MaxWidth > 0.f && FSlateApplication::IsInitialized())
		{
			const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			FString String = Value.ToString();
			if (Measure->Measure(String, SizedFont).X > MaxWidth * Scale)
			{
				do { String.LeftChopInline(1); } while (!String.IsEmpty() && Measure->Measure(String + TEXT("…"), SizedFont).X > MaxWidth * Scale);
				Display = FText::FromString(String + TEXT("…"));
			}
		}
		FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2D(1.f), FSlateLayoutTransform(Position * Scale)),
			Display, SizedFont, ESlateDrawEffect::None, Color);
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
	FLinearColor Panel = Theme->Panel;
	Panel.A = .87f;
	const float Bottom = Bounds.Y - 26.f;

	// 탈출구·공통 남은 시간. 자료가 없으면 이름과 시각을 만들어 넣지 않는다.
	if (State)
	{
		Box({26,26}, {240,126}, Panel);
		Label({42,38}, ST(TEXT("Extraction.Title")), 13, Theme->Muted);
		Label({231,38}, GetDefault<UPDUISettings>()->ExtractionListKey.GetDisplayName(), 12, Theme->Foreground, 24);
		const FPDRaidHUDExtraction* Exit = ViewModel->GetSelectedExtraction();
		Label({42,60}, Exit ? Exit->Name : ST(TEXT("Extraction.UnavailableData")), 18, Theme->Foreground, 208);
		if (!ViewModel->SelectedExtraction.IsNone() && (!Exit || !Exit->bAvailable)) Label({42,85}, ST(TEXT("Extraction.Unavailable")), 12, Theme->Muted);
		const int32 Remaining = ViewModel->GetRemainingSeconds();
		Label({42,104}, ViewModel->HasRaidClock() ? FText::FromString(FString::Printf(TEXT("%02d:%02d"), Remaining / 60, Remaining % 60)) : ST(TEXT("Time.Unknown")), 26, Theme->Foreground);
		Label({141,119}, ST(TEXT("Time.Remaining")), 12, Theme->Muted);
		if (ViewModel->bExtractionListOpen)
		{
			const int32 Count = FMath::Min(6, ViewModel->Extractions.Num());
			const int32 Selected = ViewModel->Extractions.IndexOfByPredicate([this](const auto& P) { return P.Id == ViewModel->SelectedExtraction; });
			const int32 First = FMath::Clamp(Selected - 2, 0, ViewModel->Extractions.Num() - Count);
			Box({26,160}, {265,40.f * Count + 12.f}, Panel);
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

	// 카메라 방향에서 15도 간격의 실제 눈금을 이동시킨다.
	const float Yaw = ViewModel->GetCameraYaw();
	const float Center = Bounds.X * .5f;
	const int32 FirstTick = FMath::FloorToInt(Yaw / 15.f) - 3;
	for (int32 I = FirstTick; I < FirstTick + 8; ++I)
	{
		const float X = Center + (I * 15.f - Yaw) * 4.2f;
		Box({X,34}, {1,12}, Theme->Muted);
		Label({X - 12,52}, FText::AsNumber((I * 15 % 360 + 360) % 360), 13, Theme->Foreground);
	}
	Label({Center - 8,20}, ST(TEXT("Compass.Pointer")), 17, Theme->Foreground);
	Label({Center - 21,80}, FText::AsNumber(FMath::RoundToInt(Yaw) % 360), 14, Theme->Muted);
	Box({Center-9,Bounds.Y*.5f}, {6,1}, Theme->Foreground);
	Box({Center+3,Bounds.Y*.5f}, {6,1}, Theme->Foreground);
	Box({Center,Bounds.Y*.5f-9}, {1,6}, Theme->Foreground);
	Box({Center,Bounds.Y*.5f+3}, {1,6}, Theme->Foreground);

	// 동료 목록은 이름·체력·생명 상태를 표시한다. 기절 체력은 아직 전투 API가 없다.
	for (int32 I = 0; State && I < FMath::Min(3, ViewModel->Members.Num()); ++I)
	{
		const auto& Member = ViewModel->Members[I];
		const float Y = Bottom - 78.f - (FMath::Min(3, ViewModel->Members.Num()) - I) * 61.f;
		Box({26,Y}, {250,53}, Panel);
		Label({39,Y+7}, Member.Name, 14, Theme->Foreground, 115);
		FName StatusKey = TEXT("Member.Unknown");
		switch (Member.Status)
		{
		case EPDRaidHUDMemberStatus::Alive: StatusKey = TEXT("Member.Alive"); break;
		case EPDRaidHUDMemberStatus::Downed: StatusKey = TEXT("Member.Downed"); break;
		case EPDRaidHUDMemberStatus::Dead: StatusKey = TEXT("Member.Dead"); break;
		case EPDRaidHUDMemberStatus::Extracted: StatusKey = TEXT("Member.Extracted"); break;
		case EPDRaidHUDMemberStatus::Disconnected: StatusKey = TEXT("Member.Disconnected"); break;
		default: break;
		}
		Label({163,Y+9}, ST(StatusKey), 12, Theme->Muted);
		Box({39,Y+38}, {224,4}, Theme->Surface);
		if (Member.Status == EPDRaidHUDMemberStatus::Alive && Member.MaxHealth > 0.f)
			Box({39,Y+38}, {224 * FMath::Clamp(Member.Health / Member.MaxHealth, 0.f, 1.f),4}, Theme->Foreground);
	}
	Box({26,Bottom-70}, {280,70}, Panel);
	Label({40,Bottom-58}, ST(TEXT("Health.Self")), 14, Theme->Foreground);
	Label({165,Bottom-59}, ViewModel->MaxHealth > 0 ? FText::Format(ST(TEXT("Health.Format")), FText::AsNumber(FMath::CeilToInt(ViewModel->Health)), FText::AsNumber(FMath::CeilToInt(ViewModel->MaxHealth))) : ST(TEXT("Value.Unknown")), 17, Theme->Foreground);
	Box({40,Bottom-22}, {252,7}, Theme->Surface);
	if (ViewModel->MaxHealth > 0.f) Box({40,Bottom-22}, {252 * FMath::Clamp(ViewModel->Health / ViewModel->MaxHealth, 0.f, 1.f),7}, Theme->Accent);

	// 무기 번호는 장착칸을 따라간다. 선택 상태의 복제만 애니메이션 목표로 삼는다.
	const float Right = Bounds.X - 26.f;
	for (int32 I = 0; I < 2; ++I)
	{
		const float Blend = FMath::SmoothStep(0.f,1.f,WeaponBlend[I]);
		const float Width = FMath::Lerp(174.f,250.f,Blend);
		const float Height = FMath::Lerp(55.f,88.f,Blend);
		const float Y = FMath::Lerp(Bottom-154.f,Bottom-88.f,Blend);
		Box({Right-Width,Y}, {Width,Height}, FMath::Lerp(Panel,Theme->Surface,Blend));
		Label({Right-Width+9,Y+6}, FText::AsNumber(I+1), 12, Theme->Foreground);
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
	const float QuickX = Right - 485.f;
	if (ViewModel->bHasMagazine)
	{
		Label({QuickX+43,Bottom-109}, GetDefault<UPDUISettings>()->AmmoListKey.GetDisplayName(), 12, Theme->Muted, 18);
		if (BulletIcon.GetResourceObject()) Box({QuickX+65,Bottom-120}, {12,28}, Theme->Foreground, &BulletIcon);
		else { Box({QuickX+68,Bottom-117}, {7,19}, Theme->Foreground); Box({QuickX+67,Bottom-97}, {9,6}, Theme->Muted); }
		Label({QuickX+91,Bottom-124}, FText::Format(ST(TEXT("Ammo.Count")), FText::AsNumber(ViewModel->LoadedAmmo), FText::AsNumber(ViewModel->ReserveAmmo)), 26, Theme->Foreground);
		if (ViewModel->bReloading) Label({QuickX+75,Bottom-84}, ST(TEXT("Ammo.Reloading")), 12, Theme->Muted);
	}
	for (int32 I = 0; I < 4; ++I)
	{
		const float X = QuickX + I*54.f;
		Box({X,Bottom-60}, {49,60}, ViewModel->SelectedQuickslot == I ? Theme->Surface : Panel);
		if (ViewModel->SelectedQuickslot == I) Box({X,Bottom-3}, {49,3}, Theme->Accent);
		Label({X+6,Bottom-57}, FText::AsNumber(I+3), 11, Theme->Muted);
		if (ViewModel->Quickslots.IsValidIndex(I))
		{
			const auto& Item = ViewModel->Quickslots[I];
			ItemIcon({X+12,Bottom-44}, {27,27}, Item.Icon);
			if (!Item.Icon) Label({X+9,Bottom-39}, ST(Item.ItemId.IsValid() ? TEXT("Quick.Item") : TEXT("Quick.Empty")), 11, Theme->Foreground);
			if (Item.ItemId.IsValid()) Label({X+30,Bottom-17}, FText::AsNumber(Item.Count), 11, Theme->Foreground);
		}
	}
	if (ViewModel->bAmmoListOpen)
	{
		const int32 Count = FMath::Min(5, ViewModel->AmmoChoices.Num());
		const int32 Candidate = ViewModel->AmmoChoices.IndexOfByPredicate([this](const auto& C) { return C.ItemId == ViewModel->CandidateAmmo; });
		const int32 First = FMath::Clamp(Candidate - 2, 0, ViewModel->AmmoChoices.Num() - Count);
		const float MenuY = Bottom - 173.f - Count * 35.f;
		Box({QuickX,MenuY}, {255,Count*35.f+60.f}, Panel);
		Label({QuickX+12,MenuY+8}, ST(TEXT("Ammo.Title")), 13, Theme->Muted);
		for (int32 Row = 0; Row < Count; ++Row)
		{
			const int32 I = First + Row;
			const auto& Choice = ViewModel->AmmoChoices[I];
			const float Y = MenuY+34.f+Row*35.f;
			if (Choice.ItemId == ViewModel->CandidateAmmo) Box({QuickX+6,Y-2}, {243,32}, Theme->Surface);
			const int32* Grade = GetDefault<UPDUISettings>()->AmmoGradeIndices.Find(Choice.ItemId);
			// 현재 카탈로그의 Rifle.Advanced는 고급탄이다. 신규 탄종은 명시적인 등급 매핑을 쓴다.
			const int32 Rank = Grade ? *Grade : (Choice.ItemId.GetTagName() == TEXT("Item.Id.Ammo.Rifle.Advanced") ? 3 : 0);
			const FLinearColor Color = AmmoGradeColors.IsValidIndex(Rank) ? AmmoGradeColors[Rank] : FLinearColor::White;
			Label({QuickX+14,Y+3}, Choice.Name, 15, Color, Choice.ItemId == ViewModel->LoadedAmmoId ? 128 : 175);
			if (Choice.ItemId == ViewModel->LoadedAmmoId) Label({QuickX+144,Y+5}, ST(TEXT("Ammo.Loaded")), 11, Theme->Muted);
			Label({QuickX+205,Y+4}, FText::AsNumber(Choice.Count), 13, Theme->Foreground);
		}
		Label({QuickX+12,MenuY+38.f+Count*35.f}, FText::Format(ST(TEXT("Ammo.Hint")), GetDefault<UPDUISettings>()->AmmoListKey.GetDisplayName()), 11, Theme->Muted);
	}
	if (!ViewModel->Notice.IsEmpty()) Label({Center-120,Bounds.Y*.5f+85}, ViewModel->Notice, 14, Theme->Foreground);
	return Layer+1;
}
