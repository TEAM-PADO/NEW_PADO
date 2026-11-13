// Copyright PADO. All Rights Reserved.
#include "UI/Map/PDMapViewport.h"
#include "UI/Map/PDMapScreenWidget.h"

#include "Components/CanvasPanelSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Components/SizeBox.h"
#include "Components/Border.h"
#include "CommonTextBlock.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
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
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDUITheme.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/PDUISettings.h"

namespace PDMapScreen
{
	/** Vertical reach of the ground trace around the viewer, in cm. */
	constexpr float GroundTraceReach = 100000.f;
}

const UPDMapScreenWidget& UPDMapViewport::Screen() const
{
	return *CastChecked<UPDMapScreenWidget>(GetOuter());
}

void UPDMapViewport::Initialize()
{
	SetMap(UPDMapData::FindForWorld(Screen().GetWorld()));
	ExtractionPoints.Reset();
	for (TActorIterator<APDRaidExtractionPoint> It(Screen().GetWorld()); It; ++It)
		if (!It->ExitId.IsNone()) ExtractionPoints.Add(*It);
}

void UPDMapViewport::CancelDrag()
{
	bDragging = false;
	const TSharedPtr<SWidget> Slate = Screen().GetCachedWidget();
	// Release only this map's capture; another screen or local player may already own it.
	if (DragUserIndex != INDEX_NONE && Slate.IsValid() && Slate->HasMouseCaptureByUser(DragUserIndex)
		&& FSlateApplication::IsInitialized())
	{
		if (const TSharedPtr<FSlateUser> User = FSlateApplication::Get().GetUser(DragUserIndex)) User->ReleaseCursorCapture();
	}
	DragUserIndex = INDEX_NONE;
}

void UPDMapViewport::ClearDrag()
{
	bDragging = false;
	DragUserIndex = INDEX_NONE;
}

void UPDMapViewport::UpdateMapGeometry(const FGeometry& Geometry) const
{
	const FVector2D Size=Geometry.GetLocalSize();
	// Resolve the authored viewport in this paint's local coordinates. Cached child geometry
	// can belong to the previous window/DPI transform and shifts both the map and click positions.
	FBox2D Bounds;
	if (Screen().ResolveCanvasArea(Screen().BodySwitcher,Geometry,Bounds))
	{
		ViewSize=Bounds.GetSize();
		ViewSize=FVector2D(FMath::Max(1.f,ViewSize.X),FMath::Max(1.f,ViewSize.Y));
		ViewOrigin=Bounds.Min;
	}
	else { ViewOrigin=FVector2D::ZeroVector; ViewSize=Size; }
	OverlayBounds.Reset();
	for (const TCHAR* Name : {TEXT("QuestPanel"),TEXT("LegendPanel")})
	{
		FBox2D Overlay;
		if (Screen().ResolveCanvasArea(Screen().GetWidgetFromName(Name),Geometry,Overlay)) OverlayBounds.Add(Overlay);
	}
}

bool UPDMapViewport::IsInsideMapArea(const FVector2D& Local) const
{
	return FBox2D(ViewOrigin,ViewOrigin+ViewSize).IsInsideOrOn(Local) &&
		!OverlayBounds.ContainsByPredicate([&](const FBox2D& Overlay) { return Overlay.IsInsideOrOn(Local); });
}

void UPDMapViewport::SetMap(const UPDMapData* InMap)
{
	Map = InMap && InMap->IsValidMap() ? InMap : nullptr;
	Image = Map ? Map->Image.LoadSynchronous() : nullptr;
	ImageBrush = FSlateBrush();
	if (Image)
	{
		ImageBrush.SetResourceObject(Image);
		ImageBrush.ImageSize = FVector2D(Map->ImageSize);
		ImageBrush.DrawAs = ESlateBrushDrawType::Image;
		ImageBrush.Mirroring = Map->bFlipVertically ? ESlateBrushMirrorType::Vertical : ESlateBrushMirrorType::NoMirror;
	}
	Zoom = 1.f;
	ViewCenter = Map ? FVector2D(Map->ImageSize) * .5f : FVector2D::ZeroVector;
	bDragging = false;
	if (Screen().Text_NoMap) Screen().Text_NoMap->SetVisibility(Map?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	if (auto* Region=Cast<UCommonTextBlock>(Screen().GetWidgetFromName(TEXT("Text_RegionName"))))
	{
		FText Name=PDMapUI::Text(TEXT("Map.Region"));
		if (Map) for (const auto& Definition : GetDefault<UPDGameFlowSettings>()->Regions)
			if (!Definition.Level.IsNull() && Definition.Level.ToSoftObjectPath()==Map->Level.ToSoftObjectPath()) { Name=Definition.DisplayName; break; }
		Region->SetText(Name);
	}
}

float UPDMapViewport::GetScale() const
{
	if (!Map || Map->ImageSize.X <= 0 || Map->ImageSize.Y <= 0) return 1.f;
	const float Fit = FMath::Min(ViewSize.X / Map->ImageSize.X,
		ViewSize.Y / Map->ImageSize.Y) * Screen().FitMargin;
	return FMath::Max(Fit * Zoom, UE_KINDA_SMALL_NUMBER);
}

FVector2D UPDMapViewport::LocalToImage(const FVector2D& Local) const
{
	return ViewCenter + (Local - ViewOrigin - ViewSize * .5f) / GetScale();
}

FVector2D UPDMapViewport::ImageToLocal(const FVector2D& Pixel) const
{
	return ViewOrigin + ViewSize * .5f + (Pixel - ViewCenter) * GetScale();
}

bool UPDMapViewport::WorldToLocal(const FVector2D& World, FVector2D& OutLocal) const
{
	FVector2D Pixel;
	if (!Map || !Map->WorldToImage(World, Pixel)) return false;
	OutLocal = ImageToLocal(Pixel);
	return true;
}

bool UPDMapViewport::ProjectTeammate(const FPDRaidMapPosition& Position, const APlayerState* Viewer, FVector2D& OutLocal) const
{
	return Viewer && IsValid(Position.PlayerState) && Position.PlayerState != Viewer
		&& WorldToLocal(FVector2D(Position.Location), OutLocal);
}

void UPDMapViewport::ClampView()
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

void UPDMapViewport::ZoomAt(const FVector2D& Local, const float Steps)
{
	if (!Map) return;
	const FVector2D Anchor = LocalToImage(Local);
	Zoom = FMath::Clamp(Zoom * FMath::Pow(UPDMapScreenWidget::ZoomStep, Steps), 1.f, FMath::Max(1.f, GetDefault<UPDUISettings>()->MapMaxZoom));
	ViewCenter = Anchor - (Local - ViewOrigin - ViewSize * .5f) / GetScale();
	ClampView();
}

void UPDMapViewport::PanBy(const FVector2D& LocalDelta)
{
	ViewCenter -= LocalDelta / GetScale();
	ClampView();
}

float UPDMapViewport::FindGroundZ(const FVector2D& World, const float FallbackZ) const
{
	FHitResult Hit;
	const FVector Start(World.X, World.Y, FallbackZ + PDMapScreen::GroundTraceReach);
	const FVector End(World.X, World.Y, FallbackZ - PDMapScreen::GroundTraceReach);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDMapPingGround), false, Screen().GetOwningPlayerPawn());
	return Screen().GetWorld() && Screen().GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params) ? Hit.ImpactPoint.Z : FallbackZ;
}

void UPDMapViewport::HandleRightClick(const FVector2D& Local)
{
	if (!IsInsideMapArea(Local)) return;
	APlayerController* Controller = Screen().GetOwningPlayer();
	UPDMapPingComponent* Pings = UPDMapPingComponent::Find(Controller);
	if (!Map || !Pings) return;
	// 내 핑 자리를 다시 우클릭하면 취소한다. 다른 사람의 핑은 건드리지 않는다.
	if (const APDMapPingState* State = APDMapPingState::Find(Screen().GetWorld()))
	{
		const FPDMapPing* Own = State->FindPing(Controller->PlayerState);
		FVector2D Center;
		if (Own && WorldToLocal(FVector2D(Own->Location), Center)
			&& FVector2D::Distance(Center, Local) <= GetDefault<UPDUISettings>()->MapPingCancelRadius)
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

FReply UPDMapViewport::OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UpdateMapGeometry(InGeometry);
	const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	if (!IsInsideMapArea(Local))
	{
		bDragging=false; DragUserIndex=INDEX_NONE;
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && Screen().GetCachedWidget().IsValid())
	{
		bDragging = true;
		DragUserIndex = InMouseEvent.GetUserIndex();
		LastDragPosition = Local;
		return FReply::Handled().CaptureMouse(Screen().GetCachedWidget().ToSharedRef());
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		HandleRightClick(Local);
		return FReply::Handled();
	}
	return FReply::Handled();
}

FReply UPDMapViewport::OnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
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

FReply UPDMapViewport::OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && bDragging)
	{
		bDragging = false;
		DragUserIndex = INDEX_NONE;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Handled();
}

FReply UPDMapViewport::OnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	UpdateMapGeometry(InGeometry);
	const FVector2D Local = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
	if (!IsInsideMapArea(Local)) return FReply::Handled();
	ZoomAt(Local, InMouseEvent.GetWheelDelta());
	if (bDragging) LastDragPosition = Local;
	return FReply::Handled();
}

int32 UPDMapViewport::Paint(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements,
	int32 BaseLayer, const FWidgetStyle& InWidgetStyle) const
{
	if (!Map) return BaseLayer;
	UpdateMapGeometry(AllottedGeometry);
	float PresentationScale=1.f;
	if (const auto* Reference=Cast<USizeBox>(Screen().GetWidgetFromName(TEXT("Size_MapDesign"))))
	{
		const FVector2D Design(Reference->GetWidthOverride(),Reference->GetHeightOverride());
		if (Design.X>0 && Design.Y>0) PresentationScale=FMath::Min(AllottedGeometry.GetLocalSize().X/Design.X,AllottedGeometry.GetLocalSize().Y/Design.Y);
	}
	const auto* Theme=UPDUITheme::Resolve(&Screen());
	const auto* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FLinearColor Shadow=Screen().MarkerShadow;
	const auto Box=[&](int32 Layer,const FVector2D& Position,const FVector2D& Extent,const FLinearColor& Color,const FSlateBrush* Brush=nullptr)
	{
		FSlateDrawElement::MakeBox(OutDrawElements,Layer,AllottedGeometry.ToPaintGeometry(Extent,FSlateLayoutTransform(Position)),Brush?Brush:White,ESlateDrawEffect::None,Color);
	};
	const auto Lines=[&](int32 Layer,const TArray<FVector2D>& Points,const FLinearColor& Color,float Thickness)
	{
		FSlateDrawElement::MakeLines(OutDrawElements,Layer,AllottedGeometry.ToPaintGeometry(),Points,ESlateDrawEffect::None,Color,true,Thickness);
	};
	auto Font=Screen().PingFont.FontObject?Screen().PingFont:FCoreStyle::GetDefaultFontStyle("Regular",Screen().PingFont.Size);
	Font.Size*=PresentationScale;
	const auto TextSize=[&](const FText& Text,int32)
	{
		return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text,Font);
	};
	const auto Label=[&](int32 Layer,const FVector2D& Position,const FText& Text,int32,const FLinearColor& Color)
	{
		FSlateDrawElement::MakeText(OutDrawElements,Layer,AllottedGeometry.ToPaintGeometry(FVector2D(1),FSlateLayoutTransform(Position+FVector2D(PresentationScale))),Text,Font,ESlateDrawEffect::None,Shadow);
		FSlateDrawElement::MakeText(OutDrawElements,Layer+1,AllottedGeometry.ToPaintGeometry(FVector2D(1),FSlateLayoutTransform(Position)),Text,Font,ESlateDrawEffect::None,Color);
	};
	const int32 MapLayer = BaseLayer + 1;
	const int32 TeamLayer = MapLayer + 2;
	const int32 MarkerLayer = TeamLayer + 3;
	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry.ToPaintGeometry(ViewSize,FSlateLayoutTransform(ViewOrigin))));
		const FVector2D Origin = ImageToLocal(FVector2D::ZeroVector);
		const FVector2D Extent = FVector2D(Map->ImageSize) * GetScale();
		if (Image)
		{
			Box(MapLayer, Origin, Extent, FLinearColor::White, &ImageBrush);
			// Presentation-only edge blend; the original map texture/calibration stay intact.
			if (const auto* Window=Cast<UBorder>(Screen().GetWidgetFromName(TEXT("MapWindow"))))
			{
				const FLinearColor Face=Window->Background.GetTint(InWidgetStyle)*Window->GetBrushColor();
				FLinearColor Clear=Face;Clear.A=0;
				const float Fade=FMath::Min(Extent.X,Extent.Y)*.06f;
				const auto Edge=[&](FVector2D Position,FVector2D Size,EOrientation Direction,bool bReverse)
				{
					const FVector2D End=Size;
					FSlateDrawElement::MakeGradient(OutDrawElements,MapLayer+1,AllottedGeometry.ToPaintGeometry(Size,FSlateLayoutTransform(Position)),
						{FSlateGradientStop(FVector2D::ZeroVector,bReverse?Clear:Face),FSlateGradientStop(End,bReverse?Face:Clear)},Direction);
				};
				// Slate's orientation describes the stop lines, perpendicular to the fade.
				Edge(Origin,{Fade,Extent.Y},Orient_Vertical,false);
				Edge(Origin+FVector2D(Extent.X-Fade,0),{Fade,Extent.Y},Orient_Vertical,true);
				Edge(Origin,{Extent.X,Fade},Orient_Horizontal,false);
				Edge(Origin+FVector2D(0,Extent.Y-Fade),{Extent.X,Fade},Orient_Horizontal,true);
			}
		}
		else
		{
			// 이미지가 아직 없으면(L-20 전) 지도 범위와 격자만 그린다.
			Box(MapLayer, Origin, Extent, Theme->Surface);
			for (float Step = 0.f; Step <= Map->ImageSize.X; Step += Screen().GridStep)
			{
				Lines(MapLayer + 1, {ImageToLocal({Step, 0.f}), ImageToLocal({Step, float(Map->ImageSize.Y)})}, Theme->Muted, 1.f);
			}
			for (float Step = 0.f; Step <= Map->ImageSize.Y; Step += Screen().GridStep)
			{
				Lines(MapLayer + 1, {ImageToLocal({0.f, Step}), ImageToLocal({float(Map->ImageSize.X), Step})}, Theme->Muted, 1.f);
			}
		}

		const UWorld* World = Screen().GetWorld();
		const APlayerController* Controller = Screen().GetOwningPlayer();
		const APDRaidGameState* Raid = World ? World->GetGameState<APDRaidGameState>() : nullptr;
		if (Raid && Controller && Controller->PlayerState)
		{
			const FVector2D DotSize(Screen().PingSize * .55f * PresentationScale);
			for (const FPDRaidMapPosition& Position : Raid->GetRaidMapPositions())
			{
				FVector2D Center;
				if (!ProjectTeammate(Position, Controller->PlayerState, Center)) continue;

				const FLinearColor Color = PDMapUI::PingColor(World, Position.PlayerState);
				const auto Diamond = [&](const FVector2D& Size, const FLinearColor& Tint)
				{
					FSlateDrawElement::MakeRotatedBox(OutDrawElements, TeamLayer,
						AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(Center - Size * .5f)), White,
						ESlateDrawEffect::None, UE_PI * .25f, TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, Tint);
				};
				Diamond(DotSize + FVector2D(4.f * PresentationScale), Shadow);
				Diamond(DotSize, Color);
				const FText Initial = PDMapUI::Initial(Position.PlayerState);
				const FVector2D Size = TextSize(Initial, Screen().PingFont.Size);
				Label(TeamLayer + 1, Center - FVector2D(Size.X * .5f, Size.Y + DotSize.Y), Initial, Screen().PingFont.Size, FLinearColor::White);
			}
		}

		// Use the placed extraction actors; the UI never predicts extraction completion.
		for (const auto& WeakPoint : ExtractionPoints)
		{
			const auto* Point = WeakPoint.Get();
			FVector2D Center;
			if (!Point || !WorldToLocal(FVector2D(Point->GetActorLocation()), Center)) continue;
			const FVector2D MarkerSize(FVector2D(Screen().ExtractionMarkerBrush.ImageSize)*PresentationScale);
			if (Screen().ExtractionMarkerBrush.GetResourceObject())
				Box(MarkerLayer, Center - MarkerSize * .5f, MarkerSize, Screen().ExtractionMarkerBrush.GetTint(InWidgetStyle), &Screen().ExtractionMarkerBrush);
			Label(MarkerLayer + 2, Center + Screen().ExtractionLabelOffset*PresentationScale, FText::FromName(Point->ExitId), Screen().PingFont.Size, Theme->Foreground);
		}

		// 파티 핑: 찍은 사람 색·이니셜. 내 핑은 흰 테두리로 구분한다.
		TArray<FPDMapPing> Pings;
		if (const APDMapPingState* State = APDMapPingState::Find(World)) State->GetCurrentPings(Pings);
		for (const FPDMapPing& Ping : Pings)
		{
			FVector2D Center;
			if (!WorldToLocal(FVector2D(Ping.Location), Center)) continue;
			const float PingSize=Screen().PingSize*PresentationScale;
			const float Half = PingSize * .5f;
			const bool bMine = Controller && Ping.Owner == Controller->PlayerState;
			Box(MarkerLayer, Center - FVector2D(Half + 3.f*PresentationScale), FVector2D(PingSize + 6.f*PresentationScale), bMine ? FLinearColor::White : Shadow);
			Box(MarkerLayer + 1, Center - FVector2D(Half), FVector2D(PingSize), PDMapUI::PingColor(World, Ping.Owner));
			const FText Initial = PDMapUI::Initial(Ping.Owner);
			Label(MarkerLayer + 2, Center - TextSize(Initial, 13) * .5f, Initial, 13, FLinearColor::White);
		}

		// 내 위치·방향(관전 중이면 보고 있는 시점).
		FVector ViewLocation = FVector::ZeroVector;
		FRotator ViewRotation = FRotator::ZeroRotator;
		if (Controller) Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
		if (const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr) ViewLocation = Pawn->GetActorLocation();
		FVector2D Center;
		if (Controller && WorldToLocal(FVector2D(ViewLocation), Center))
		{
			const FVector2D Forward = Map->WorldDirectionToImage(FVector2D(FMath::Cos(FMath::DegreesToRadians(ViewRotation.Yaw)), FMath::Sin(FMath::DegreesToRadians(ViewRotation.Yaw))));
			const FVector2D MarkerSize(FVector2D(Screen().PlayerMarkerBrush.ImageSize)*PresentationScale);
			if (Screen().PlayerMarkerBrush.GetResourceObject())
				FSlateDrawElement::MakeRotatedBox(OutDrawElements, MarkerLayer + 4,
					AllottedGeometry.ToPaintGeometry(MarkerSize, FSlateLayoutTransform(Center - MarkerSize * .5f)),
					&Screen().PlayerMarkerBrush, ESlateDrawEffect::None, FMath::Atan2(Forward.Y,Forward.X) + UE_HALF_PI,
					TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, Screen().PlayerMarkerBrush.GetTint(InWidgetStyle));
			if (Screen().PlayerCenterBrush.GetResourceObject())
			{
				const FVector2D DotSize(FVector2D(Screen().PlayerCenterBrush.ImageSize)*PresentationScale);
				Box(MarkerLayer + 5, Center - DotSize * .5f, DotSize,
					PDMapUI::PingColor(World, Controller->PlayerState) * Screen().PlayerCenterBrush.GetTint(InWidgetStyle), &Screen().PlayerCenterBrush);
			}
		}
	OutDrawElements.PopClip();
	return MarkerLayer+6;
}
