#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Raid/PDRaidHUDUMG.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Map/PDMapPingState.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDInputKeyWidget.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/PDUISettings.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

using namespace PDRaidHUDUMG;

namespace
{
	void SetRowVisibility(UWidget* Widget, bool bVisible)
	{
		const ESlateVisibility Visibility = bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
		if (Widget && Widget->GetVisibility() != Visibility) Widget->SetVisibility(Visibility);
	}

	FText MemberStatusText(const FPDRaidHUDMember& Member)
	{
		const auto ST = &UPDRaidHUDViewModel::Text;
		switch (Member.Status)
		{
		case EPDRaidHUDMemberStatus::Alive: return FText::GetEmpty();
		case EPDRaidHUDMemberStatus::Downed:
			if (Member.bBeingRevived) return ST(TEXT("Member.Reviving"));
			if (Member.DownedSeconds >= 0.f)
				return FText::Format(ST(TEXT("Member.DownedSeconds")), FText::AsNumber(FMath::CeilToInt(Member.DownedSeconds)));
			return ST(TEXT("Member.Downed"));
		case EPDRaidHUDMemberStatus::Dead: return ST(TEXT("Member.Dead"));
		case EPDRaidHUDMemberStatus::Extracted: return ST(TEXT("Member.Extracted"));
		case EPDRaidHUDMemberStatus::Disconnected: return ST(TEXT("Member.Disconnected"));
		case EPDRaidHUDMemberStatus::Extracting: return ST(TEXT("Member.Extracting"));
		case EPDRaidHUDMemberStatus::Left: return ST(TEXT("Member.Left"));
		default: return ST(TEXT("Member.Unknown"));
		}
	}

	UVerticalBox* AddSpectatingOverlay(UWidgetTree& Tree, UCanvasPanel& Canvas, const UTextBlock* Notice,
		const FPDRaidHUDPresentation& Style)
	{
		auto* Group = Tree.ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Group_Spectating"));
		auto* CanvasSlot = Canvas.AddChildToCanvas(Group);
		CanvasSlot->SetAnchors(FAnchors(.5f, 1.f));
		CanvasSlot->SetAlignment(FVector2D(.5f, 1.f));
		CanvasSlot->SetPosition(FVector2D(0.f, -16.f));
		CanvasSlot->SetAutoSize(true);
		Group->SetRenderTransformPivot(FVector2D(.5f, 1.f));

		const auto AddText = [&](FName Name, const FText& Value, int32 Size, bool bBold)
		{
			auto* Label = Tree.ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
			FSlateFontInfo Font = Notice ? Notice->GetFont() : FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), Size);
			Font.Size = Size;
			if (bBold) Font.TypefaceFontName = TEXT("Bold");
			Label->SetFont(Font);
			Label->SetText(Value);
			Label->SetColorAndOpacity(FSlateColor(bBold ? Style.Foreground : Style.Muted));
			Label->SetShadowOffset(FVector2D(1.f, 1.f));
			Label->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, .85f));
			return Label;
		};
		auto* Title = AddText(TEXT("Text_SpectatingTarget"), FText::GetEmpty(), 18, true);
		Title->SetJustification(ETextJustify::Center);
		Group->AddChildToVerticalBox(Title);

		auto* Hints = Tree.ConstructWidget<UHorizontalBox>();
		auto* HintsSlot = Group->AddChildToVerticalBox(Hints);
		HintsSlot->SetHorizontalAlignment(HAlign_Center);
		HintsSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
		const auto AddHint = [&](const FText& Key, const FText& Action, float Gap)
		{
			auto* Keycap = Tree.ConstructWidget<UBorder>();
			Keycap->SetPadding(FMargin(6.f, 1.f));
			Keycap->SetBrush(FSlateRoundedBoxBrush(Style.Surface.CopyWithNewOpacity(.75f), 4.f,
				Style.Muted.CopyWithNewOpacity(.55f), 1.f));
			Keycap->SetContent(AddText(NAME_None, Key, 13, false));
			auto* KeySlot = Hints->AddChildToHorizontalBox(Keycap);
			KeySlot->SetPadding(FMargin(Gap, 0.f, 6.f, 0.f));
			KeySlot->SetVerticalAlignment(VAlign_Center);
			Hints->AddChildToHorizontalBox(AddText(NAME_None, Action, 13, false))->SetVerticalAlignment(VAlign_Center);
		};
		AddHint(NSLOCTEXT("PDRaidHUD", "SpectateLeftClick", "좌클릭"), NSLOCTEXT("PDRaidHUD", "SpectateNext", "다음 대상"), 0.f);
		AddHint(NSLOCTEXT("PDRaidHUD", "SpectateRightClick", "우클릭"), NSLOCTEXT("PDRaidHUD", "SpectatePrevious", "이전 대상"), 16.f);
		return Group;
	}
}

void UPDRaidHUDWidget::UpdateResponsiveScale(const FGeometry& Geometry, bool bPreview)
{
	const FVector2D Size = bPreview ? FVector2D(1280.f, 720.f) : Geometry.GetLocalSize();
	if (Size.X <= 0.f || Size.Y <= 0.f) return;
	const float Scale = FMath::Min(FMath::Min(Size.X / 1280.f, Size.Y / 720.f) * GetHUDScale(),
		FMath::Min(Size.X / 1024.f, Size.Y / 620.f));
	for (const TCHAR* Name : { TEXT("Group_Players"), TEXT("Group_Items"), TEXT("Group_Compass"),
		TEXT("Group_Context"), TEXT("Group_Reticle"), TEXT("Group_Exits"), TEXT("Group_Spectating") })
	{
		if (UWidget* Group = GetWidgetFromName(Name))
		{
			// 표시 배율만 곱하고 저장한 각 부품의 배치와 크기는 유지한다.
			FVector2D* Authored = AuthoredScales.Find(Group);
			if (!Authored) Authored = &AuthoredScales.Add(Group, Group->GetRenderTransform().Scale);
			Group->SetRenderScale(*Authored * Scale);
			FVector2D* Translation = AuthoredTranslations.Find(Group);
			if (!Translation) Translation = &AuthoredTranslations.Add(Group, Group->GetRenderTransform().Translation);
			if (const auto* GroupSlot = Cast<UCanvasPanelSlot>(Group->Slot))
				Group->SetRenderTranslation(*Translation + GroupSlot->GetPosition() * (Scale - 1.f));
		}
	}
}

void UPDRaidHUDWidget::FMemberRow::Bind(UUserWidget* InRow, UWidget* InContainer)
{
	*this = FMemberRow();
	Row = InRow;
	Container = InContainer;
	NameLabel = Find<UTextBlock>(InRow, TEXT("Text_Name"));
	HealthLabel = Find<UTextBlock>(InRow, TEXT("Text_Health"));
	StatusLabel = Find<UTextBlock>(InRow, TEXT("Text_Status"));
	Identity = Find<UImage>(InRow, TEXT("Image_Identity"));
	HealthBar = Find<UProgressBar>(InRow, TEXT("Bar_Health"));
}

void UPDRaidHUDWidget::FMemberRow::SetVisible(bool bVisible) const
{
	SetRowVisibility(Container.Get(), bVisible);
	SetRowVisibility(Row.Get(), bVisible);
}

void UPDRaidHUDWidget::FMemberRow::Refresh(const FText& Name, float Health, float Maximum, const FText& Status, bool bHealthVisible,
	const FLinearColor& IdentityColor, TOptional<FLinearColor> StateColor, const FLinearColor& Muted)
{
	if (UTextBlock* Label = NameLabel.Get(); Label && !Label->GetText().EqualTo(Name)) Label->SetText(Name);
	if (UTextBlock* Label = HealthLabel.Get())
	{
		const TOptional<FIntPoint> Numbers = bHealthVisible && Maximum > 0.f
			? TOptional<FIntPoint>(FIntPoint(FMath::CeilToInt(Health), FMath::CeilToInt(Maximum))) : TOptional<FIntPoint>();
		if (DisplayedHealth != Numbers || !bDisplayedHealthVisible.IsSet() || bDisplayedHealthVisible.GetValue() != bHealthVisible)
		{
			FText Text;
			if (Numbers.IsSet())
			{
				Text = FText::Format(UPDRaidHUDViewModel::Text(TEXT("Health.Format")),
					FText::AsNumber(Numbers->X), FText::AsNumber(Numbers->Y));
			}
			else if (bHealthVisible) Text = UPDRaidHUDViewModel::Text(TEXT("Value.Unknown"));
			Label->SetText(Text);
			DisplayedHealth = Numbers;
			bDisplayedHealthVisible = bHealthVisible;
		}
	}
	if (UTextBlock* Label = StatusLabel.Get())
	{
		if (!Label->GetText().EqualTo(Status)) Label->SetText(Status);
		SetRowVisibility(Label, !Status.IsEmpty());
		const FSlateColor Color(StateColor.Get(Muted));
		if (Label->GetColorAndOpacity() != Color) Label->SetColorAndOpacity(Color);
	}
	if (UImage* Image = Identity.Get(); Image && Image->GetColorAndOpacity() != IdentityColor)
	{
		Image->SetColorAndOpacity(IdentityColor);
	}
	if (UProgressBar* Bar = HealthBar.Get())
	{
		if (!AuthoredBarColor.IsSet()) AuthoredBarColor = Bar->GetFillColorAndOpacity();
		const FLinearColor Color = StateColor.Get(AuthoredBarColor.GetValue());
		const float Percent = bHealthVisible && Maximum > 0.f ? FMath::Clamp(Health / Maximum, 0.f, 1.f) : 0.f;
		if (Bar->GetFillColorAndOpacity() != Color) Bar->SetFillColorAndOpacity(Color);
		if (Bar->GetPercent() != Percent) Bar->SetPercent(Percent);
	}
}

void UPDRaidHUDWidget::BindMemberRows()
{
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(TeamRows); ++Index)
	{
		TeamRows[Index].Bind(Find<UUserWidget>(this, *FString::Printf(TEXT("Member_%d"), Index)),
			GetWidgetFromName(*FString::Printf(TEXT("Size_Member_%d"), Index)));
	}
	SelfRow.Bind(Find<UUserWidget>(this, TEXT("Member_Self")), nullptr);
}

void UPDRaidHUDWidget::RefreshMemberRows(const UPDRaidHUDViewModel& Data, bool bPreview)
{
	const auto ST = [](FName Key) { return UPDRaidHUDViewModel::Text(Key); };
	const auto& PreviewColors = GetDefault<UPDUISettings>()->MapPingColors;
	const auto IdentityColor = [&](const APlayerState* Owner, int32 PreviewIndex)
	{
		return bPreview && !PreviewColors.IsEmpty() ? PreviewColors[PreviewIndex % PreviewColors.Num()] : PDMapUI::PingColor(GetWorld(), Owner);
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(TeamRows); ++Index)
	{
		FMemberRow& Row = TeamRows[Index];
		const bool bVisible = Data.Members.IsValidIndex(Index);
		Row.SetVisible(bVisible);
		if (!bVisible) continue;

		const FPDRaidHUDMember& Member = Data.Members[Index];
		const bool bDowned = Member.Status == EPDRaidHUDMemberStatus::Downed;
		TOptional<FLinearColor> Color;
		if (bDowned || Member.Status == EPDRaidHUDMemberStatus::Dead) Color = Presentation.Negative;
		else if (Member.Status == EPDRaidHUDMemberStatus::Extracting) Color = Presentation.Accent;
		else if (Member.Status == EPDRaidHUDMemberStatus::Extracted) Color = Presentation.Positive;
		Row.Refresh(Member.Name, bDowned ? Member.DownedHealth : Member.Health, bDowned ? Member.MaxDownedHealth : Member.MaxHealth,
			MemberStatusText(Member), bDowned || Member.Status == EPDRaidHUDMemberStatus::Alive || Member.Status == EPDRaidHUDMemberStatus::Extracting,
			IdentityColor(Member.PlayerState, Index + 1), Color, Presentation.Muted);
	}

	FText SelfStatus;
	const bool bSelfFinished = Data.SelfStatus == EPDRaidHUDMemberStatus::Extracted || Data.SelfStatus == EPDRaidHUDMemberStatus::Dead
		|| Data.SelfStatus == EPDRaidHUDMemberStatus::Left;
	if (bSelfFinished) SelfStatus = ST(Data.SelfStatus == EPDRaidHUDMemberStatus::Extracted ? TEXT("Member.Extracted")
		: Data.SelfStatus == EPDRaidHUDMemberStatus::Left ? TEXT("Member.Left") : TEXT("Member.Dead"));
	else if (Data.bDowned) SelfStatus = Data.bBeingRevived ? ST(TEXT("Member.Reviving")) : Data.DownedSeconds >= 0.f
		? FText::Format(ST(TEXT("Health.DownedWait")), FText::AsNumber(FMath::CeilToInt(Data.DownedSeconds))) : ST(TEXT("Health.Downed"));
	SelfRow.Refresh(Data.SelfName.IsEmpty() ? ST(TEXT("Health.Self")) : Data.SelfName,
		Data.bDowned ? Data.DownedHealth : Data.Health, Data.bDowned ? Data.MaxDownedHealth : Data.MaxHealth, SelfStatus, !bSelfFinished,
		IdentityColor(Data.SelfPlayerState, 0), Data.SelfStatus == EPDRaidHUDMemberStatus::Extracted ? TOptional<FLinearColor>(Presentation.Positive)
		: Data.bDowned || bSelfFinished ? TOptional<FLinearColor>(Presentation.Negative) : TOptional<FLinearColor>(), Presentation.Muted);
}

void UPDRaidHUDWidget::RefreshVisuals(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, bool bPreview, const float DeltaSeconds)
{
	const APDRaidGameState* State = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	const FName Menu = GetDefault<UPDUISettings>()->MainMenuMap;
	const bool bVisible = bPreview || (GetWorld() && GetWorld()->IsGameWorld()
		&& (Menu.IsNone() || !GetWorld()->GetMapName().EndsWith(Menu.ToString()))
		&& (!State || (State->HasMatchStarted() && !State->HasMatchEnded())));
	Show(GetWidgetFromName(TEXT("Canvas_HUD")), bVisible);
	if (!bVisible) return;
	const auto ST = [](FName Key) { return UPDRaidHUDViewModel::Text(Key); };
	const APlayerController* Viewer = Data.GetOwningPlayerController();
	const bool bSpectating = !bPreview && State && Viewer && Viewer->IsInState(NAME_Spectating);
	auto* SpectatingGroup = Find<UVerticalBox>(this, TEXT("Group_Spectating"));
	if (bSpectating && !SpectatingGroup && WidgetTree)
	{
		if (auto* Canvas = Find<UCanvasPanel>(this, TEXT("Canvas_HUD")))
			SpectatingGroup = AddSpectatingOverlay(*WidgetTree, *Canvas, Find<UTextBlock>(this, TEXT("Text_Notice")), Presentation);
	}
	Show(SpectatingGroup, bSpectating);
	if (bSpectating && SpectatingGroup)
	{
		const auto* ViewedPawn = Cast<APawn>(Viewer->GetViewTarget());
		const auto* ViewedPlayer = IsValid(ViewedPawn) ? ViewedPawn->GetPlayerState() : nullptr;
		FText TargetText = NSLOCTEXT("PDRaidHUD", "SpectatingWaiting", "관전 대기 중");
		if (IsValid(ViewedPlayer) && ViewedPlayer != Viewer->PlayerState)
		{
			const auto* Member = Data.Members.FindByPredicate([ViewedPlayer](const FPDRaidHUDMember& Entry)
			{
				return Entry.PlayerState == ViewedPlayer;
			});
			FText Status = Member ? MemberStatusText(*Member) : ST(TEXT("Member.Unknown"));
			if (Member && Member->Status == EPDRaidHUDMemberStatus::Alive) Status = ST(TEXT("Member.Alive"));
			TargetText = FText::Format(NSLOCTEXT("PDRaidHUD", "SpectatingTarget", "관전 중 · {0} · {1}"),
				FText::FromString(ViewedPlayer->GetPlayerName()), Status);
		}
		Text(this, TEXT("Text_SpectatingTarget"), TargetText);
	}
	UpdateResponsiveScale(Geometry, bPreview);
	RefreshMemberRows(Data, bPreview);

	const auto ItemSlot = [&](UUserWidget* ItemWidget, const FPDRaidHUDItem& Item, const FText& Key, bool bSelected, bool bWeapon)
	{
		if (!ItemWidget) return;
		Text(ItemWidget, TEXT("Text_Key"), Key);
		Text(ItemWidget, TEXT("Text_Count"), FText::AsNumber(Item.Count));
		Show(ItemWidget->GetWidgetFromName(TEXT("Text_Count")), Item.ItemId.IsValid() && !bWeapon);
		Show(ItemWidget->GetWidgetFromName(TEXT("Frame_Selected")), bSelected);
		Show(ItemWidget->GetWidgetFromName(TEXT("Frame_Default")), !bSelected);
		Show(ItemWidget->GetWidgetFromName(TEXT("Missing_Icon")), Item.ItemId.IsValid() && !Item.Icon);
		Texture(ItemWidget, TEXT("Image_Item"), Item.ItemId.IsValid() ? Item.Icon : nullptr);
		Texture(ItemWidget, TEXT("Image_ItemShadow"), Item.ItemId.IsValid() ? Item.Icon : nullptr);
	};
	for (const TCHAR* Name : { TEXT("Quick_Slots"), TEXT("Size_Weapon_0"), TEXT("Size_Weapon_1") })
		Show(GetWidgetFromName(Name), !bSpectating);
	for (int32 I = 0; I < 4; ++I)
		ItemSlot(Find<UUserWidget>(this, *FString::Printf(TEXT("Quick_%d"), I)), Data.Quickslots.IsValidIndex(I) ? Data.Quickslots[I] : FPDRaidHUDItem(),
			PDInventoryUI::GetQuickslotKeyText(I, this), Data.SelectedQuickslot == I, false);
	for (int32 I = 0; I < 2; ++I)
	{
		ItemSlot(Find<UUserWidget>(this, *FString::Printf(TEXT("Weapon_%d"), I)), Data.Weapons.IsValidIndex(I) ? Data.Weapons[I] : FPDRaidHUDItem(),
			FText::AsNumber(I + 1), Data.SelectedWeapon == I && Data.SelectedQuickslot == INDEX_NONE, true);
	}
	UpdateWeaponStack(Data, DeltaSeconds, bPreview);
	const auto AmmoColor = [this](const FGameplayTag Id)
	{
		const int32* Grade = GetDefault<UPDUISettings>()->AmmoGradeIndices.Find(Id);
		const int32 Rank = Grade ? *Grade : Id.GetTagName() == TEXT("Item.Id.Ammo.Rifle.Advanced") ? 3 : 0;
		return AmmoGradeColors.IsValidIndex(Rank) ? AmmoGradeColors[Rank] : FLinearColor::White;
	};
	Show(GetWidgetFromName(TEXT("Ammo_Area")), Data.bHasMagazine);
	Text(this, TEXT("Text_Ammo"), FText::Format(ST(TEXT("Ammo.Count")), FText::AsNumber(Data.LoadedAmmo), FText::AsNumber(Data.ReserveAmmo)));
	Text(this, TEXT("Text_Reloading"), ST(TEXT("Ammo.Reloading")));
	Show(GetWidgetFromName(TEXT("Text_Reloading")), Data.bReloading);
	if (auto* Key = Find<UPDInputKeyWidget>(this, TEXT("Key_Ammo"))) Key->SetKey(GetDefault<UPDUISettings>()->AmmoListKey);
	if (auto* Bullet = Find<UImage>(this, TEXT("Image_Bullet")))
	{
		if (BulletIcon.GetResourceObject()) Bullet->SetBrush(BulletIcon);
		Bullet->SetColorAndOpacity(AmmoColor(Data.LoadedAmmoId.IsValid() ? Data.LoadedAmmoId : Data.ReserveAmmoId));
	}

	Show(GetWidgetFromName(TEXT("Ammo_List")), Data.bAmmoListOpen);
	Text(this, TEXT("Text_AmmoTitle"), ST(TEXT("Ammo.Title")));
	Text(this, TEXT("Text_AmmoHint"), FText::Format(ST(TEXT("Ammo.Hint")), GetDefault<UPDUISettings>()->AmmoListKey.GetDisplayName(false)));
	const int32 AmmoCount = FMath::Min(5, Data.AmmoChoices.Num());
	const int32 Candidate = Data.AmmoChoices.IndexOfByPredicate([&](const auto& Choice) { return Choice.ItemId == Data.CandidateAmmo; });
	const int32 AmmoFirst = FMath::Clamp(Candidate - 2, 0, Data.AmmoChoices.Num() - AmmoCount);
	for (int32 I = 0; I < 5; ++I)
	{
		auto* Row = Find<UUserWidget>(this, *FString::Printf(TEXT("AmmoRow_%d"), I));
		Show(Row, I < AmmoCount);
		if (!Row || I >= AmmoCount) continue;
		const auto& Choice = Data.AmmoChoices[AmmoFirst + I];
		Text(Row, TEXT("Text_Name"), Choice.Name);
		Text(Row, TEXT("Text_Value"), FText::AsNumber(Choice.Count));
		Text(Row, TEXT("Text_Status"), FText::GetEmpty());
		if (auto* Loaded = Find<UImage>(Row, TEXT("Image_Loaded")))
		{
			if (BulletIcon.GetResourceObject()) Loaded->SetBrush(BulletIcon);
			Loaded->SetColorAndOpacity(AmmoColor(Choice.ItemId));
			Show(Loaded, Choice.ItemId == Data.LoadedAmmoId);
		}
		const bool bFocused = Data.bAmmoListOpen && Choice.ItemId == Data.CandidateAmmo;
		UWidget* Selection = Row->GetWidgetFromName(TEXT("Selection"));
		if (Selection && bFocused && !Selection->IsVisible())
		{
			if (auto* Border = Cast<UBorder>(Selection))
				if (auto* Material = Border->GetDynamicMaterial())
					Material->SetScalarParameterValue(TEXT("StartedAt"), float(FPlatformTime::Seconds() - GStartTime));
		}
		Show(Selection, bFocused);
		for (const TCHAR* Label : {TEXT("Text_Name"), TEXT("Text_Value")})
			if (auto* TextWidget = Find<UTextBlock>(Row, Label))
			{
				TextWidget->SetColorAndOpacity(FSlateColor(bFocused ? FMath::Lerp(Presentation.Accent, FLinearColor::White, .65f) : Presentation.Foreground));
				const FName Typeface(bFocused ? TEXT("Bold") : TEXT("Medium"));
				if (TextWidget->GetFont().TypefaceFontName != Typeface)
				{
					FSlateFontInfo Font = TextWidget->GetFont();
					Font.TypefaceFontName = Typeface;
					TextWidget->SetFont(Font);
				}
			}
	}
	Show(GetWidgetFromName(TEXT("Exit_List")), (State || bPreview) && Data.bExtractionListOpen);
	const int32 Exits = FMath::Min(6, Data.Extractions.Num());
	const int32 SelectedExit = Data.Extractions.IndexOfByPredicate([&](const auto& Point) { return Point.Id == Data.SelectedExtraction; });
	const int32 ExitFirst = FMath::Clamp(SelectedExit - 2, 0, Data.Extractions.Num() - Exits);
	for (int32 I = 0; I < 6; ++I)
	{
		auto* Row = Find<UUserWidget>(this, *FString::Printf(TEXT("ExitRow_%d"), I));
		Show(Row, I < Exits);
		if (!Row || I >= Exits) continue;
		const auto& Point = Data.Extractions[ExitFirst + I];
		Text(Row, TEXT("Text_Name"), Point.Name);
		Text(Row, TEXT("Text_Value"), FText::GetEmpty());
		Text(Row, TEXT("Text_Status"), Point.bAvailable ? FText::GetEmpty() : ST(TEXT("Extraction.Unavailable")));
		Show(Row->GetWidgetFromName(TEXT("Selection")), Point.Id == Data.SelectedExtraction);
	}

	const float Yaw = bPreview ? PreviewYaw : Data.GetCameraYaw();
	const int32 FirstTick = FMath::FloorToInt(Yaw / 15.f) - 3;
	for (int32 I = 0; I < 8; ++I)
	{
		auto* Tick = Find<UUserWidget>(this, *FString::Printf(TEXT("Tick_%d"), I));
		if (!Tick) continue;
		const int32 Degree = ((FirstTick + I) * 15 % 360 + 360) % 360;
		Tick->SetRenderTranslation(FVector2D(((FirstTick + I) * 15.f - Yaw) * CompassUnitsPerDegree, 0.f));
		FName Cardinal = NAME_None;
		switch (Degree) { case 0: Cardinal = TEXT("Compass.North"); break; case 90: Cardinal = TEXT("Compass.East"); break;
		case 180: Cardinal = TEXT("Compass.South"); break; case 270: Cardinal = TEXT("Compass.West"); break; default: break; }
		const bool bMajor = Degree % 30 == 0;
		Show(Tick->GetWidgetFromName(TEXT("Line_Major")), bMajor);
		Show(Tick->GetWidgetFromName(TEXT("Shadow_Major")), false);
		Show(Tick->GetWidgetFromName(TEXT("Shadow_Minor")), false);
		Show(Tick->GetWidgetFromName(TEXT("Line_Minor")), !bMajor);
		Show(Tick->GetWidgetFromName(TEXT("Text_Number")), bMajor && Cardinal.IsNone());
		Show(Tick->GetWidgetFromName(TEXT("Text_Cardinal")), !Cardinal.IsNone());
		Text(Tick, TEXT("Text_Number"), FText::AsNumber(Degree));
		if (!Cardinal.IsNone()) Text(Tick, TEXT("Text_Cardinal"), ST(Cardinal));
	}
	Show(GetWidgetFromName(TEXT("Text_Heading")), false);
	TArray<FPDMapPing> Pings;
	if (const auto* PingState = APDMapPingState::Find(GetWorld()); !bPreview && PingState) PingState->GetCurrentPings(Pings);
	FVector ViewLocation = FVector::ZeroVector; FRotator ViewRotation = FRotator::ZeroRotator;
	if (const auto* Owner = GetOwningPlayer()) Owner->GetPlayerViewPoint(ViewLocation, ViewRotation);
	for (int32 I = 0; I < 4; ++I)
	{
		auto* Ping = Find<UUserWidget>(this, *FString::Printf(TEXT("Ping_%d"), I));
		Show(Ping, I < Pings.Num());
		if (!Ping || !Pings.IsValidIndex(I)) continue;
		float Offset, Meters;
		PDMapUI::BearingTo(ViewLocation, Yaw, Pings[I].Location, Offset, Meters);
		Ping->SetRenderTranslation(FVector2D(FMath::Clamp(Offset * CompassUnitsPerDegree, -CompassPingReach, CompassPingReach), 0.f));
		const FLinearColor Color = PDMapUI::PingColor(GetWorld(), Pings[I].Owner);
		if (auto* Marker = Find<UImage>(Ping, TEXT("Image_Marker"))) Marker->SetColorAndOpacity(Color);
		Text(Ping, TEXT("Text_Initial"), PDMapUI::Initial(Pings[I].Owner));
		Text(Ping, TEXT("Text_Distance"), PDMapUI::DistanceText(Meters));
		if (auto* Distance = Find<UTextBlock>(Ping, TEXT("Text_Distance"))) Distance->SetColorAndOpacity(FSlateColor(Color));
	}

	const bool bAction = Data.bTimedAction && (!Data.bDowned || Data.bTimedActionIsBeingRevived) && Data.TimedActionDuration > 0.f;
	const bool bRevive = !bAction && Data.bShowRevivePrompt && !Data.bDowned;
	Show(GetWidgetFromName(TEXT("Action_Gauge")), bAction);
	Show(GetWidgetFromName(TEXT("Revive_Hint")), bRevive);
	Show(GetWidgetFromName(TEXT("Use_Hints")), !bAction && !bRevive && Data.bShowUseHints && !Data.bDowned);
	FNumberFormattingOptions Decimal; Decimal.MinimumFractionalDigits = Decimal.MaximumFractionalDigits = 1;
	Text(this, TEXT("Text_Action"), Data.TimedActionLabel);
	Text(this, TEXT("Text_ActionSeconds"), FText::Format(ST(TEXT("Gauge.Seconds")), FText::AsNumber(Data.TimedActionRemaining, &Decimal)));
	if (auto* Bar = Find<UProgressBar>(this, TEXT("Bar_Action"))) Bar->SetPercent(bAction ? FMath::Clamp(1.f - Data.TimedActionRemaining / Data.TimedActionDuration, 0.f, 1.f) : 0.f);
	Text(this, TEXT("Text_Revive"), FText::Format(ST(TEXT("Hint.ReviveHold")), Data.ReviveTargetName));
	if (auto* Key = Find<UPDInputKeyWidget>(this, TEXT("Key_Revive"))) Key->SetKey(Data.ReviveInteractKey.IsValid() ? Data.ReviveInteractKey : EKeys::E);
	Text(this, TEXT("Text_UseSelf"), ST(TEXT("Hint.UseSelf")));
	Text(this, TEXT("Text_UseTeammate"), ST(TEXT("Hint.UseTeammate")));
	for (const auto& Hint : { TPair<FName, FKey>(TEXT("Self"), Data.SelfUseKey), TPair<FName, FKey>(TEXT("Teammate"), Data.TeammateUseKey) })
	{
		auto* Key = Find<UPDInputKeyWidget>(this, *FString::Printf(TEXT("Key_Use%s"), *Hint.Key.ToString()));
		const FSlateBrush* Custom = KeyIcons.Find(Hint.Value);
		Show(Key, !Custom);
		if (Key) Key->SetKey(Hint.Value);
		Show(GetWidgetFromName(*FString::Printf(TEXT("Size_Use%sIcon"), *Hint.Key.ToString())), Custom != nullptr);
		if (Custom) if (auto* Icon = Find<UImage>(this, *FString::Printf(TEXT("Image_Use%sIcon"), *Hint.Key.ToString()))) Icon->SetBrush(*Custom);
	}
	const bool bExtracting = Data.bExtracting && Data.ExtractionDuration > 0.f;
	Show(GetWidgetFromName(TEXT("Extraction_Gauge")), bExtracting);
	Text(this, TEXT("Text_Extraction"), Data.ExtractionRemaining > 0.f
		? FText::Format(ST(TEXT("Extraction.Countdown")), FText::AsNumber(Data.ExtractionRemaining, &Decimal)) : ST(TEXT("Extraction.Finishing")));
	if (auto* Bar = Find<UProgressBar>(this, TEXT("Bar_Extraction"))) Bar->SetPercent(bExtracting ? FMath::Clamp(1.f - Data.ExtractionRemaining / Data.ExtractionDuration, 0.f, 1.f) : 0.f);
	Text(this, TEXT("Text_Notice"), Data.Notice);
	Show(GetWidgetFromName(TEXT("Text_Notice")), !Data.Notice.IsEmpty());
	const FVector2D Size = Geometry.GetLocalSize();
	const float Scale = bPreview ? GetHUDScale() : FMath::Min(FMath::Min(Size.X / 1280.f, Size.Y / 720.f) * GetHUDScale(), FMath::Min(Size.X / 1024.f, Size.Y / 620.f));
	RefreshCombat(Data, Geometry, Scale, bPreview);
}

void UPDRaidHUDWidget::RefreshDesignerPreview()
{
	auto* Data = NewObject<UPDRaidHUDViewModel>(this);
	Data->SelfName = FText::FromString(TEXT("나")); Data->Health = Data->MaxHealth = 100.f;
	for (int32 I = 0; I < FMath::Clamp(PreviewPartySize - 1, 0, 3); ++I)
	{
		auto& Member = Data->Members.AddDefaulted_GetRef();
		Member.Name = FText::FromString(FString::Printf(TEXT("탐사자 %02d"), I + 1));
		Member.Health = 78.f - I * 26.f; Member.MaxHealth = 100.f; Member.Status = EPDRaidHUDMemberStatus::Alive;
	}
	Data->Weapons.SetNum(2); Data->Quickslots.SetNum(4);
	if (PreviewState != EPDRaidHUDPreview::Empty)
	{
		const auto Bandage = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"));
		Data->Quickslots[0].ItemId = Bandage; Data->Quickslots[0].Count = 3;
		Data->Quickslots[0].Icon = LoadObject<UTexture2D>(nullptr, TEXT("/Game/PADO/Item/Mesh/MedicalAmmoSet/Bandage/T_Bandage_Realism_Icon.T_Bandage_Realism_Icon"));
		Data->Quickslots[1].ItemId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Medkit")); Data->Quickslots[1].Count = 1;
		Data->Quickslots[1].Icon = LoadObject<UTexture2D>(nullptr, TEXT("/Game/PADO/Item/Mesh/MedicalAmmoSet/Medkit/T_Medkit_Realism_Icon.T_Medkit_Realism_Icon"));
		Data->SelectedQuickslot = 0;
	}
	Data->bDowned = PreviewState == EPDRaidHUDPreview::Downed || PreviewState == EPDRaidHUDPreview::Reviving;
	Data->DownedHealth = 42.f; Data->MaxDownedHealth = 60.f; Data->DownedSeconds = 21.f;
	Data->bBeingRevived = PreviewState == EPDRaidHUDPreview::Reviving;
	Data->bTimedAction = Data->bTimedActionIsBeingRevived = Data->bBeingRevived;
	Data->TimedActionDuration = 5.f; Data->TimedActionRemaining = 2.5f; Data->TimedActionLabel = UPDRaidHUDViewModel::Text(TEXT("Member.Reviving"));
	Data->bHasMagazine = Data->bAmmoListOpen = PreviewState == EPDRaidHUDPreview::AmmoSelection;
	if (Data->bAmmoListOpen)
	{
		Data->Weapons[0].ItemId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Weapon.AssaultRifle"), false);
		Data->SelectedQuickslot = INDEX_NONE; Data->SelectedWeapon = 0;
		Data->LoadedAmmo = 7; Data->ReserveAmmo = 120;
		for (int32 I = 0; I < 2; ++I)
		{
			auto& Choice = Data->AmmoChoices.AddDefaulted_GetRef();
			Choice.ItemId = FGameplayTag::RequestGameplayTag(I ? TEXT("Item.Id.Ammo.Rifle.Advanced") : TEXT("Item.Id.Ammo.Rifle.Basic"));
			Choice.Name = FText::FromString(I ? TEXT("고급 소총탄") : TEXT("소총탄")); Choice.Count = I ? 30 : 120;
		}
		Data->LoadedAmmoId = Data->AmmoChoices[0].ItemId; Data->CandidateAmmo = Data->AmmoChoices[1].ItemId;
	}
	Data->bExtracting = PreviewState == EPDRaidHUDPreview::Extracting;
	Data->ExtractionDuration = 5.f; Data->ExtractionRemaining = 3.2f;
	if (PreviewState == EPDRaidHUDPreview::Hit || PreviewState == EPDRaidHUDPreview::Headshot || PreviewState == EPDRaidHUDPreview::Blocked)
	{
		Data->HitMarkerKind = PreviewState == EPDRaidHUDPreview::Headshot ? EPDHitMarkerKind::Head : PreviewState == EPDRaidHUDPreview::Blocked ? EPDHitMarkerKind::Blocked : EPDHitMarkerKind::Penetrated;
		Data->HitFeedbackRemaining = GetHitMarkerSeconds(Data->HitMarkerKind) * .6f;
	}
	RefreshVisuals(*Data, GetCachedGeometry(), true);
}
