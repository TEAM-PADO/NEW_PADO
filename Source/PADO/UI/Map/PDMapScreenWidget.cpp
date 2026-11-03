// Copyright PADO. All Rights Reserved.
#include "UI/Map/PDMapScreenWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "CommonTextBlock.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDButtonBase.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Map/PDMapData.h"
#include "Map/PDMapPingComponent.h"
#include "Map/PDMapPingState.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/PDUISettings.h"
#include "UI/NPC/Service/PDServiceViewModel.h"

namespace PDMapScreen
{
	/** Vertical reach of the ground trace around the viewer, in cm. */
	constexpr float GroundTraceReach = 100000.f;
}

UPDMapScreenWidget::UPDMapScreenWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EPDUIInputMode::Menu;
	bIsBackHandler = true;
	PingFont.Size=13;
	SetIsFocusable(true);
	SetClipping(EWidgetClipping::ClipToBounds);
}

TSharedRef<SWidget> UPDMapScreenWidget::RebuildWidget()
{
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Map/WBP_MapScreen.WBP_MapScreen_C"));
#define PD_MAP_BIND(Name,Type) Name=PDUIAuthored::Find<Type>(*this,TEXT(#Name))
	PD_MAP_BIND(BodySwitcher,UWidgetSwitcher);
	PD_MAP_BIND(MapViewport,UWidget);
	PD_MAP_BIND(Text_NoMap,UCommonTextBlock);
	PD_MAP_BIND(Text_QuestEmpty,UCommonTextBlock);
	PD_MAP_BIND(Text_Hint,UCommonTextBlock);
	PD_MAP_BIND(Button_MapTab,UButton);
	PD_MAP_BIND(Button_QuestTab,UButton);
	PD_MAP_BIND(Selected_MapTab,UWidget);
	PD_MAP_BIND(Selected_QuestTab,UWidget);
	PD_MAP_BIND(QuestScrollBox,UScrollBox);
	PD_MAP_BIND(QuestList,UVerticalBox);
	PD_MAP_BIND(QuestEntryTemplate,UBorder);
	PD_MAP_BIND(ObjectiveTemplate,UCommonTextBlock);
#undef PD_MAP_BIND
	if (!bControlsBound && Button_MapTab && Button_QuestTab)
	{
		Button_MapTab->OnClicked.AddUniqueDynamic(this,&ThisClass::HandleMapTabClicked);
		Button_QuestTab->OnClicked.AddUniqueDynamic(this,&ThisClass::HandleQuestTabClicked);
		bControlsBound=true;
	}
	return Super::RebuildWidget();
}

void UPDMapScreenWidget::UpdateMapGeometry(const FGeometry& Geometry) const
{
	const FVector2D Size=Geometry.GetLocalSize();
	// Resolve the authored viewport in this paint's local coordinates. Cached child geometry
	// can belong to the previous window/DPI transform and shifts both the map and click positions.
	if (auto* Layout=BodySwitcher?Cast<UCanvasPanelSlot>(BodySwitcher->Slot):nullptr)
	{
		const auto Anchors=Layout->GetAnchors(); const auto Offsets=Layout->GetOffsets();
		const auto Alignment=Layout->GetAlignment();
		const FVector2D Span=Size*(FVector2D(Anchors.Maximum)-FVector2D(Anchors.Minimum));
		ViewSize=FVector2D(Anchors.IsStretchedHorizontal()?Span.X-Offsets.Left-Offsets.Right:Offsets.Right,
			Anchors.IsStretchedVertical()?Span.Y-Offsets.Top-Offsets.Bottom:Offsets.Bottom);
		ViewSize=FVector2D(FMath::Max(1.f,ViewSize.X),FMath::Max(1.f,ViewSize.Y));
		ViewOrigin=Size*FVector2D(Anchors.Minimum)+FVector2D(Offsets.Left,Offsets.Top)-ViewSize*FVector2D(Alignment);
	}
	else { ViewOrigin=FVector2D::ZeroVector; ViewSize=Size; }
}

bool UPDMapScreenWidget::IsInsideMapArea(const FVector2D& Local) const
{
	return FBox2D(ViewOrigin,ViewOrigin+ViewSize).IsInsideOrOn(Local);
}

void UPDMapScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 내 화살표와 핑은 매 프레임 움직일 수 있다.
	ForceVolatile(true);
	SetVisibility(ESlateVisibility::Visible);
	SetMap(UPDMapData::FindForWorld(GetWorld()));
	ExtractionPoints.Reset();
	for (TActorIterator<APDRaidExtractionPoint> It(GetWorld()); It; ++It)
		if (!It->ExitId.IsNone()) ExtractionPoints.Add(*It);
	SelectTab(false);
}

void UPDMapScreenWidget::SelectTab(const bool bQuests)
{
	bQuestTab = bQuests;
	bDragging = false;
	if (BodySwitcher) BodySwitcher->SetActiveWidgetIndex(bQuests?1:0);
	if (QuestScrollBox) QuestScrollBox->SetScrollOffset(0.f);
	if (Text_Hint) Text_Hint->SetText(PDMapUI::Text(bQuests?TEXT("Quest.Hint"):TEXT("Map.Hint")));
	if (Selected_MapTab) Selected_MapTab->SetVisibility(bQuests?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	if (Selected_QuestTab) Selected_QuestTab->SetVisibility(bQuests?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
	QuestRevision = INDEX_NONE;
	if (bQuestTab) RefreshQuests();
}

void UPDMapScreenWidget::HandleMapTabClicked() { SelectTab(false); }
void UPDMapScreenWidget::HandleQuestTabClicked() { SelectTab(true); }

TArray<FPDMapQuestEntry> UPDMapScreenWidget::BuildQuestEntries(const FPDServiceRuntimeState& State, const UDataTable* Table)
{
	TArray<FPDMapQuestEntry> Entries;
	if (!Table) return Entries;
	TArray<FName> Ids = State.AcceptedQuests;
	Ids.Sort(FNameLexicalLess());
	FName Previous;
	for (const FName Id : Ids)
	{
		if (Id == Previous || State.CompletedQuests.Contains(Id)) continue;
		Previous = Id;
		if (const FPDServiceQuestData* Quest = Table->FindRow<FPDServiceQuestData>(Id, TEXT("Raid quest list"), false))
		{
			FPDMapQuestEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.Title = UPDServiceViewModel::Text(*Quest->TitleKey.ToString());
			for (const FPDServiceQuestItem& Item : Quest->Materials)
			{
				const FText ItemName = UPDServiceViewModel::Text(*(TEXT("Item.") + Item.ItemId.ToString()));
				Entry.Objectives.Add(FText::Format(PDMapUI::Text(TEXT("Quest.GoalMaterial")), ItemName, FText::AsNumber(Item.Count)));
			}
			if (Entry.Objectives.IsEmpty())
			{
				Entry.Objectives.Add(Quest->AcceptLineKey.IsNone() ? PDMapUI::Text(TEXT("Quest.GoalUnavailable")) :
					FText::Format(PDMapUI::Text(TEXT("Quest.GoalDescription")), UPDServiceViewModel::Text(*Quest->AcceptLineKey.ToString())));
			}
		}
	}
	return Entries;
}

void UPDMapScreenWidget::RefreshQuests()
{
	const APlayerController* Controller = GetOwningPlayer();
	UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	if (!Service)
	{
		QuestService.Reset();
		QuestRevision = INDEX_NONE;
		bQuestsAvailable = false;
		QuestEntries.Reset();
		RefreshQuestView();
		return;
	}
	const FPDServiceRuntimeState& State = Service->GetRuntimeState();
	if (QuestService == Service && QuestRevision == State.Revision) return;
	const UDataTable* Table = Service->GetServiceQuests();
	bQuestsAvailable = Table != nullptr;
	QuestEntries = BuildQuestEntries(State, Table);
	QuestService = Service;
	QuestRevision = Table ? State.Revision : INDEX_NONE;
	RefreshQuestView();
}

void UPDMapScreenWidget::NativeOnDeactivated()
{
	bDragging = false;
	const TSharedPtr<SWidget> Slate = GetCachedWidget();
	// Release only this map's capture; another screen or local player may already own it.
	if (DragUserIndex != INDEX_NONE && Slate.IsValid() && Slate->HasMouseCaptureByUser(DragUserIndex)
		&& FSlateApplication::IsInitialized())
	{
		if (const TSharedPtr<FSlateUser> User = FSlateApplication::Get().GetUser(DragUserIndex)) User->ReleaseCursorCapture();
	}
	DragUserIndex = INDEX_NONE;
	Super::NativeOnDeactivated();
}

void UPDMapScreenWidget::SetMap(const UPDMapData* InMap)
{
	Map = InMap && InMap->IsValidMap() ? InMap : nullptr;
	Image = Map ? Map->Image.LoadSynchronous() : nullptr;
	ImageBrush = FSlateBrush();
	if (Image)
	{
		ImageBrush.SetResourceObject(Image);
		ImageBrush.ImageSize = FVector2D(Map->ImageSize);
		ImageBrush.DrawAs = ESlateBrushDrawType::Image;
	}
	Zoom = 1.f;
	ViewCenter = Map ? FVector2D(Map->ImageSize) * .5f : FVector2D::ZeroVector;
	bDragging = false;
	if (Text_NoMap) Text_NoMap->SetVisibility(Map?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
}

void UPDMapScreenWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (bQuestTab) RefreshQuests();
	UpdateMapGeometry(MyGeometry);
	ClampView();
	// 레이드가 끝나면 지도도 닫는다(캠프에는 지도가 없다).
	const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	if (IsActivated() && (!Raid || Raid->HasMatchEnded())) DeactivateWidget();
}

float UPDMapScreenWidget::GetScale() const
{
	if (!Map || Map->ImageSize.X <= 0 || Map->ImageSize.Y <= 0) return 1.f;
	const float Fit = FMath::Min(ViewSize.X / Map->ImageSize.X,
		ViewSize.Y / Map->ImageSize.Y) * FitMargin;
	return FMath::Max(Fit * Zoom, UE_KINDA_SMALL_NUMBER);
}

FVector2D UPDMapScreenWidget::LocalToImage(const FVector2D& Local) const
{
	return ViewCenter + (Local - ViewOrigin - ViewSize * .5f) / GetScale();
}

FVector2D UPDMapScreenWidget::ImageToLocal(const FVector2D& Pixel) const
{
	return ViewOrigin + ViewSize * .5f + (Pixel - ViewCenter) * GetScale();
}

void UPDMapScreenWidget::ClampView()
{
	if (!Map) return;
	// 확대하지 않으면 지도 전체가 가운데에 보이고, 확대하면 지도 밖으로 끌려 나가지 않는다.
	const FVector2D Half = ViewSize * .5f / GetScale();
	const FVector2D Image2D(Map->ImageSize);
	for (int32 Axis = 0; Axis < 2; ++Axis)
	{
		ViewCenter[Axis] = Half[Axis] * 2.f >= Image2D[Axis] ? Image2D[Axis] * .5f : FMath::Clamp(ViewCenter[Axis], Half[Axis], Image2D[Axis] - Half[Axis]);
	}
}

void UPDMapScreenWidget::ZoomAt(const FVector2D& Local, const float Steps)
{
	if (!Map) return;
	const FVector2D Anchor = LocalToImage(Local);
	Zoom = FMath::Clamp(Zoom * FMath::Pow(ZoomStep, Steps), 1.f, FMath::Max(1.f, GetDefault<UPDUISettings>()->MapMaxZoom));
	ViewCenter = Anchor - (Local - ViewOrigin - ViewSize * .5f) / GetScale();
	ClampView();
}

void UPDMapScreenWidget::PanBy(const FVector2D& LocalDelta)
{
	ViewCenter -= LocalDelta / GetScale();
	ClampView();
}

float UPDMapScreenWidget::FindGroundZ(const FVector2D& World, const float FallbackZ) const
{
	FHitResult Hit;
	const FVector Start(World.X, World.Y, FallbackZ + PDMapScreen::GroundTraceReach);
	const FVector End(World.X, World.Y, FallbackZ - PDMapScreen::GroundTraceReach);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDMapPingGround), false, GetOwningPlayerPawn());
	return GetWorld() && GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params) ? Hit.ImpactPoint.Z : FallbackZ;
}

void UPDMapScreenWidget::HandleRightClick(const FVector2D& Local)
{
	if (bQuestTab || !IsInsideMapArea(Local)) return;
	APlayerController* Controller = GetOwningPlayer();
	UPDMapPingComponent* Pings = UPDMapPingComponent::Find(Controller);
	if (!Map || !Pings) return;
	// 내 핑 자리를 다시 우클릭하면 취소한다. 다른 사람의 핑은 건드리지 않는다.
	if (const APDMapPingState* State = APDMapPingState::Find(GetWorld()))
	{
		const FPDMapPing* Own = State->FindPing(Controller->PlayerState);
		FVector2D Pixel;
		if (Own && Map->WorldToImage(FVector2D(Own->Location), Pixel)
			&& FVector2D::Distance(ImageToLocal(Pixel), Local) <= GetDefault<UPDUISettings>()->MapPingCancelRadius)
		{
			Pings->RequestClearPing();
			return;
		}
	}
	FVector2D World;
	if (!Map->ImageToWorld(LocalToImage(Local), World) || !Map->ContainsWorld(World)) return;
	FVector ViewLocation = FVector::ZeroVector;
	FRotator ViewRotation = FRotator::ZeroRotator;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	Pings->RequestPing(FVector(World.X, World.Y, FindGroundZ(World, ViewLocation.Z)));
}

FReply UPDMapScreenWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UpdateMapGeometry(InGeometry);
	const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	if (!IsInsideMapArea(Local))
	{
		bDragging=false; DragUserIndex=INDEX_NONE;
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (bQuestTab) return FReply::Handled();
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && GetCachedWidget().IsValid())
	{
		bDragging = true;
		DragUserIndex = InMouseEvent.GetUserIndex();
		LastDragPosition = Local;
		return FReply::Handled().CaptureMouse(GetCachedWidget().ToSharedRef());
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		HandleRightClick(Local);
		return FReply::Handled();
	}
	return FReply::Handled();
}

FReply UPDMapScreenWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UPDMapScreenWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!bDragging) return FReply::Handled();
	if (!InMouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
	{
		bDragging = false;
		DragUserIndex = INDEX_NONE;
		return FReply::Handled().ReleaseMouseCapture();
	}
	const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	PanBy(Local - LastDragPosition);
	LastDragPosition = Local;
	return FReply::Handled();
}

FReply UPDMapScreenWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && bDragging)
	{
		bDragging = false;
		DragUserIndex = INDEX_NONE;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Handled();
}

FReply UPDMapScreenWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UpdateMapGeometry(InGeometry);
	const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	if (!IsInsideMapArea(Local)) return FReply::Handled();
	if (bQuestTab)
	{
		if (QuestScrollBox) QuestScrollBox->SetScrollOffset(FMath::Max(0.f,QuestScrollBox->GetScrollOffset()-InMouseEvent.GetWheelDelta()*QuestScrollStep));
		return FReply::Handled();
	}
	ZoomAt(Local, InMouseEvent.GetWheelDelta());
	if (bDragging) LastDragPosition = Local;
	return FReply::Handled();
}

void UPDMapScreenWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	bDragging = false;
	DragUserIndex = INDEX_NONE;
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}

FReply UPDMapScreenWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == GetDefault<UPDUISettings>()->MapKey || Key == EKeys::Tab || Key == EKeys::Escape)
	{
		if (!InKeyEvent.IsRepeat()) DeactivateWidget();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

bool UPDMapScreenWidget::NativeOnHandleBackAction()
{
	DeactivateWidget();
	return true;
}

int32 UPDMapScreenWidget::NativePaint(const FPaintArgs& Args,const FGeometry& AllottedGeometry,const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,int32 LayerId,const FWidgetStyle& InWidgetStyle,bool bParentEnabled) const
{
	const int32 BaseLayer=Super::NativePaint(Args,AllottedGeometry,MyCullingRect,OutDrawElements,LayerId,InWidgetStyle,bParentEnabled);
	if (bQuestTab || !Map) return BaseLayer;
	UpdateMapGeometry(AllottedGeometry);
	const auto* Theme=UPDUITheme::Resolve(this);
	const auto* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FLinearColor Shadow=MarkerShadow;
	const auto Box=[&](int32 Layer,const FVector2D& Position,const FVector2D& Extent,const FLinearColor& Color,const FSlateBrush* Brush=nullptr)
	{
		FSlateDrawElement::MakeBox(OutDrawElements,Layer,AllottedGeometry.ToPaintGeometry(Extent,FSlateLayoutTransform(Position)),Brush?Brush:White,ESlateDrawEffect::None,Color);
	};
	const auto Lines=[&](int32 Layer,const TArray<FVector2D>& Points,const FLinearColor& Color,float Thickness)
	{
		FSlateDrawElement::MakeLines(OutDrawElements,Layer,AllottedGeometry.ToPaintGeometry(),Points,ESlateDrawEffect::None,Color,true,Thickness);
	};
	const auto Font=PingFont.FontObject?PingFont:FCoreStyle::GetDefaultFontStyle("Regular",PingFont.Size);
	const auto TextSize=[&](const FText& Text,int32)
	{
		return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text,Font);
	};
	const auto Label=[&](int32 Layer,const FVector2D& Position,const FText& Text,int32,const FLinearColor& Color)
	{
		FSlateDrawElement::MakeText(OutDrawElements,Layer,AllottedGeometry.ToPaintGeometry(FVector2D(1),FSlateLayoutTransform(Position+FVector2D(1))),Text,Font,ESlateDrawEffect::None,Shadow);
		FSlateDrawElement::MakeText(OutDrawElements,Layer+1,AllottedGeometry.ToPaintGeometry(FVector2D(1),FSlateLayoutTransform(Position)),Text,Font,ESlateDrawEffect::None,Color);
	};
	const int32 MapLayer=BaseLayer+1,MarkerLayer=BaseLayer+3;
	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry.ToPaintGeometry(ViewSize,FSlateLayoutTransform(ViewOrigin))));
		const FVector2D Origin = ImageToLocal(FVector2D::ZeroVector);
		const FVector2D Extent = FVector2D(Map->ImageSize) * GetScale();
		if (Image)
		{
			Box(MapLayer, Origin, Extent, FLinearColor::White, &ImageBrush);
		}
		else
		{
			// 이미지가 아직 없으면(L-20 전) 지도 범위와 격자만 그린다.
			Box(MapLayer, Origin, Extent, Theme->Surface);
			for (float Step = 0.f; Step <= Map->ImageSize.X; Step += GridStep)
			{
				Lines(MapLayer + 1, {ImageToLocal({Step, 0.f}), ImageToLocal({Step, float(Map->ImageSize.Y)})}, Theme->Muted, 1.f);
			}
			for (float Step = 0.f; Step <= Map->ImageSize.Y; Step += GridStep)
			{
				Lines(MapLayer + 1, {ImageToLocal({0.f, Step}), ImageToLocal({float(Map->ImageSize.X), Step})}, Theme->Muted, 1.f);
			}
		}

		// Use the placed extraction actors; the UI never predicts extraction completion.
		for (const auto& WeakPoint : ExtractionPoints)
		{
			const auto* Point = WeakPoint.Get();
			FVector2D Pixel;
			if (!Point || !Map->WorldToImage(FVector2D(Point->GetActorLocation()), Pixel)) continue;
			const FVector2D Center = ImageToLocal(Pixel);
			const FVector2D MarkerSize(ExtractionMarkerBrush.ImageSize);
			if (ExtractionMarkerBrush.GetResourceObject())
				Box(MarkerLayer, Center - MarkerSize * .5f, MarkerSize, ExtractionMarkerBrush.GetTint(InWidgetStyle), &ExtractionMarkerBrush);
			Label(MarkerLayer + 2, Center + ExtractionLabelOffset, FText::FromName(Point->ExitId), PingFont.Size, Theme->Foreground);
		}

		// 파티 핑: 찍은 사람 색·이니셜. 내 핑은 흰 테두리로 구분한다.
		const APlayerController* Controller = GetOwningPlayer();
		TArray<FPDMapPing> Pings;
		if (const APDMapPingState* State = APDMapPingState::Find(GetWorld())) State->GetCurrentPings(Pings);
		for (const FPDMapPing& Ping : Pings)
		{
			FVector2D Pixel;
			if (!Map->WorldToImage(FVector2D(Ping.Location), Pixel)) continue;
			const FVector2D Center = ImageToLocal(Pixel);
			const float Half = PingSize * .5f;
			const bool bMine = Controller && Ping.Owner == Controller->PlayerState;
			Box(MarkerLayer, Center - FVector2D(Half + 3.f), FVector2D(PingSize + 6.f), bMine ? FLinearColor::White : Shadow);
			Box(MarkerLayer + 1, Center - FVector2D(Half), FVector2D(PingSize), PDMapUI::PingColor(GetWorld(), Ping.Owner));
			const FText Initial = PDMapUI::Initial(Ping.Owner);
			Label(MarkerLayer + 2, Center - TextSize(Initial, 13) * .5f, Initial, 13, FLinearColor::White);
		}

		// 내 위치·방향(관전 중이면 보고 있는 시점).
		FVector ViewLocation = FVector::ZeroVector;
		FRotator ViewRotation = FRotator::ZeroRotator;
		if (Controller) Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
		if (const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr) ViewLocation = Pawn->GetActorLocation();
		FVector2D Pixel;
		if (Controller && Map->WorldToImage(FVector2D(ViewLocation), Pixel))
		{
			const FVector2D Center = ImageToLocal(Pixel);
			const FVector2D Forward = Map->WorldDirectionToImage(FVector2D(FMath::Cos(FMath::DegreesToRadians(ViewRotation.Yaw)), FMath::Sin(FMath::DegreesToRadians(ViewRotation.Yaw))));
			const FVector2D MarkerSize(PlayerMarkerBrush.ImageSize);
			if (PlayerMarkerBrush.GetResourceObject())
				FSlateDrawElement::MakeRotatedBox(OutDrawElements, MarkerLayer + 4,
					AllottedGeometry.ToPaintGeometry(MarkerSize, FSlateLayoutTransform(Center - MarkerSize * .5f)),
					&PlayerMarkerBrush, ESlateDrawEffect::None, FMath::Atan2(Forward.Y,Forward.X) + UE_HALF_PI,
					TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, PlayerMarkerBrush.GetTint(InWidgetStyle));
			if (PlayerCenterBrush.GetResourceObject())
			{
				const FVector2D DotSize(PlayerCenterBrush.ImageSize);
				Box(MarkerLayer + 5, Center - DotSize * .5f, DotSize,
					PDMapUI::PingColor(GetWorld(), Controller->PlayerState) * PlayerCenterBrush.GetTint(InWidgetStyle), &PlayerCenterBrush);
			}
		}
	OutDrawElements.PopClip();
	return MarkerLayer+6;
}

void UPDMapScreenWidget::RefreshQuestView()
{
	if (!QuestList || !QuestEntryTemplate || !ObjectiveTemplate) return;
	QuestList->ClearChildren();
	if (Text_QuestEmpty)
	{
		Text_QuestEmpty->SetText(PDMapUI::Text(bQuestsAvailable?TEXT("Quest.Empty"):TEXT("Quest.Unavailable")));
		Text_QuestEmpty->SetVisibility(QuestEntries.IsEmpty()?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
	}
	for (const auto& Entry:QuestEntries)
	{
		auto* Row=PDUIAuthored::Clone(*this,QuestEntryTemplate.Get());
		QuestList->AddChildToVerticalBox(Row); PDUIAuthored::CopyVerticalSlot(*QuestEntryTemplate,*Row);
		if (auto* Title=Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row,TEXT("QuestTitle")))) Title->SetText(Entry.Title);
		if (auto* Goals=Cast<UVerticalBox>(PDUIAuthored::FindDescendant(*Row,TEXT("QuestObjectives"))))
			for (const auto& Goal:Entry.Objectives)
			{
				auto* Text=PDUIAuthored::Clone(*this,ObjectiveTemplate.Get()); Text->SetText(Goal);
				Goals->AddChildToVerticalBox(Text); PDUIAuthored::CopyVerticalSlot(*ObjectiveTemplate,*Text);
			}
	}
}
