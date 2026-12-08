// Copyright PADO. All Rights Reserved.
#include "UI/Map/PDMapViewport.h"
#include "UI/Map/PDMapScreenWidget.h"

#include "Components/CanvasPanelSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Components/SizeBox.h"
#include "CommonTextBlock.h"
#include "Core/Raid/PDCaveChargePoint.h"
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
#include "HAL/PlatformTime.h"
#include "Map/PDMapData.h"
#include "Map/PDMapPingComponent.h"
#include "Map/PDMapPingState.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "UI/Map/PDMapStyle.h"
#include "UI/Map/PDMapMarkerDrawing.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/PDUISettings.h"

namespace PDMapScreen
{
	/** Vertical reach of the ground trace around the viewer, in cm. */
	constexpr float GroundTraceReach = 100000.f;
	/** How long the opening ring around my arrow shows, and one ring's expansion time, in seconds. */
	constexpr double PlayerHighlightSeconds = 2.4;
	constexpr double PlayerRingPeriod = 1.2;
	constexpr int32 PlayerRingSegments = 40;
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
	if (Size.X <= 0.f || Size.Y <= 0.f) return;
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
	ClampView();
	OverlayBounds.Reset();
	for (const TCHAR* Name : {TEXT("QuestPanel"),TEXT("LegendPanel"),TEXT("Button_ToggleQuests"),
		TEXT("Button_ToggleLegend"),TEXT("Button_CenterOnPlayer"),TEXT("Button_ShowEntireMap")})
	{
		const UWidget* Panel=Screen().GetWidgetFromName(Name);
		if (!Panel || !Panel->IsVisible()) continue;
		FBox2D Overlay;
		if (Screen().ResolveCanvasArea(Panel,Geometry,Overlay)) OverlayBounds.Add(Overlay);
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
	const FVector2D North = Map ? Map->WorldDirectionToImage({1.,0.}) : FVector2D(0.,-1.);
	DisplayRotationCS = FVector2D(-North.Y,-North.X);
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
	bFitWholeMap = false;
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
	const FVector2D Size = GetDisplayImageSize();
	const float Horizontal = ViewSize.X / Size.X;
	const float Vertical = ViewSize.Y / Size.Y;
	const float Fit = bFitWholeMap ? FMath::Min(Horizontal, Vertical)
		: FMath::Max(Horizontal, Vertical) * FMath::Max(1.f,Screen().FitMargin);
	return FMath::Max(Fit * Zoom, UE_KINDA_SMALL_NUMBER);
}

FVector2D UPDMapViewport::RotateToDisplay(const FVector2D& Vector) const
{
	return {DisplayRotationCS.X*Vector.X-DisplayRotationCS.Y*Vector.Y,
		DisplayRotationCS.Y*Vector.X+DisplayRotationCS.X*Vector.Y};
}

FVector2D UPDMapViewport::RotateFromDisplay(const FVector2D& Vector) const
{
	return {DisplayRotationCS.X*Vector.X+DisplayRotationCS.Y*Vector.Y,
		-DisplayRotationCS.Y*Vector.X+DisplayRotationCS.X*Vector.Y};
}

FVector2D UPDMapViewport::GetDisplayImageSize() const
{
	if (!Map) return FVector2D::ZeroVector;
	const double C = FMath::Abs(DisplayRotationCS.X), S = FMath::Abs(DisplayRotationCS.Y);
	return {C*Map->ImageSize.X+S*Map->ImageSize.Y, S*Map->ImageSize.X+C*Map->ImageSize.Y};
}

FVector2D UPDMapViewport::LocalToImage(const FVector2D& Local) const
{
	return ViewCenter + RotateFromDisplay(Local - ViewOrigin - ViewSize * .5f) / GetScale();
}

FVector2D UPDMapViewport::ImageToLocal(const FVector2D& Pixel) const
{
	return ViewOrigin + ViewSize * .5f + RotateToDisplay(Pixel - ViewCenter) * GetScale();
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

void UPDMapViewport::ClampView() const
{
	if (!Map) return;
	// Any map pixel, edges included, may sit at the view centre; the uncovered window is blurred.
	// The entire-map view follows the same rule, so the map can be dragged past its edges right after opening.
	// Clamp in displayed axes, then return to texture pixels.
	const FVector2D Image2D = GetDisplayImageSize();
	const FVector2D TextureMiddle = FVector2D(Map->ImageSize)*.5;
	FVector2D Center = RotateToDisplay(ViewCenter-TextureMiddle)+Image2D*.5;
	for (int32 Axis = 0; Axis < 2; ++Axis)
	{
		Center[Axis] = FMath::Clamp(Center[Axis], 0., Image2D[Axis]);
	}
	ViewCenter = TextureMiddle+RotateFromDisplay(Center-Image2D*.5);
}

void UPDMapViewport::ZoomAt(const FVector2D& Local, const float Steps)
{
	if (!Map) return;
	const FVector2D Anchor = LocalToImage(Local);
	Zoom = FMath::Clamp(Zoom * FMath::Pow(UPDMapScreenWidget::ZoomStep, Steps), 1.f, FMath::Max(1.f, GetDefault<UPDUISettings>()->MapMaxZoom));
	ViewCenter = Anchor - RotateFromDisplay(Local - ViewOrigin - ViewSize * .5f) / GetScale();
	ClampView();
}

void UPDMapViewport::PanBy(const FVector2D& LocalDelta)
{
	ViewCenter -= RotateFromDisplay(LocalDelta) / GetScale();
	ClampView();
}

bool UPDMapViewport::FocusOnPlayer(const TOptional<float> OpeningZoom)
{
	const APlayerController* Controller = Screen().GetOwningPlayer();
	if (!Map || !Controller) return false;
	FVector Location;
	FRotator Rotation;
	Controller->GetPlayerViewPoint(Location, Rotation);
	if (const APawn* Pawn = Controller->GetPawn()) Location = Pawn->GetActorLocation();
	FVector2D Pixel;
	if (Location.ContainsNaN() || !Map->WorldToImage(FVector2D(Location), Pixel)) return false;
	CancelDrag();
	if (OpeningZoom.IsSet())
	{
		bFitWholeMap = false;
		Zoom = FMath::Clamp(OpeningZoom.GetValue(), 1.f, FMath::Max(1.f, GetDefault<UPDUISettings>()->MapMaxZoom));
	}
	ViewCenter = Pixel;
	ClampView();
	return true;
}

void UPDMapViewport::ShowEntireMap()
{
	CancelDrag();
	if (!Map) return;
	bFitWholeMap = true;
	Zoom = 1.f;
	ViewCenter = FVector2D(Map->ImageSize) * .5f;
	ClampView();
}

void UPDMapViewport::SaveView()
{
	if (!Map) return;
	SavedView = FSavedView{Screen().GetWorld(), Map.Get(), ViewCenter, Zoom, bFitWholeMap};
}

bool UPDMapViewport::RestoreView()
{
	if (!Map || !SavedView.IsSet() || SavedView->Map.Get() != Map || SavedView->World.Get() != Screen().GetWorld())
	{
		SavedView.Reset();
		return false;
	}
	CancelDrag();
	ViewCenter = SavedView->Center;
	Zoom = SavedView->Zoom;
	bFitWholeMap = SavedView->bFitWholeMap;
	ClampView();
	return true;
}

void UPDMapViewport::StartPlayerHighlight()
{
	PlayerHighlightStart = FPlatformTime::Seconds();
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
	const auto* Visuals=Screen().GetMapStyle();
	if (!Map || !Visuals) return BaseLayer;
	UpdateMapGeometry(AllottedGeometry);
	const float Scale=Screen().GetDesignScale(AllottedGeometry);
	if (Scale<=0.f) return BaseLayer;
	const auto DrawBrush=[&](int32 Layer,const FVector2D& Center,const FVector2D& Size,const FSlateBrush& Brush,
		float Radians,const FLinearColor& Tint)
	{
		if (Brush.DrawAs==ESlateBrushDrawType::NoDrawType || Size.X<=0 || Size.Y<=0) return;
		FSlateDrawElement::MakeRotatedBox(OutDrawElements,Layer,
			AllottedGeometry.ToPaintGeometry(Size,FSlateLayoutTransform(Center-Size*.5)),&Brush,
			ESlateDrawEffect::None,Radians,TOptional<FVector2f>(),FSlateDrawElement::RelativeToElement,Tint);
	};
	const auto DrawMarker=[&](int32 Layer,const FPDMapMarkerStyle& Marker,const FVector2D& Center,
		const FText& Text,const FLinearColor& ParticipantColor,bool bMine,float Heading=0.f)
	{
		PDMapMarkerDrawing::Paint(AllottedGeometry,OutDrawElements,Layer,InWidgetStyle,Marker,Center,Text,ParticipantColor,bMine,Scale,Heading);
	};
	int32 Layer=BaseLayer+1;
	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry.ToPaintGeometry(ViewSize,FSlateLayoutTransform(ViewOrigin))));
	const FVector2D ImageCenter=ImageToLocal(FVector2D(Map->ImageSize)*.5);
	const auto& Background=Image ? ImageBrush : Visuals->MissingImageBackground;
	DrawBrush(Layer,ImageCenter,FVector2D(Map->ImageSize)*GetScale(),Background,
		FMath::Atan2(DisplayRotationCS.Y,DisplayRotationCS.X),Image ? Visuals->MapImageTint : Background.GetTint(InWidgetStyle));
	if (!Image && Visuals->bShowMissingImageGrid && Visuals->GridSpacing>0.f)
	{
		const auto Line=[&](const FVector2D& A,const FVector2D& B)
		{
			FSlateDrawElement::MakeLines(OutDrawElements,Layer+1,AllottedGeometry.ToPaintGeometry(),{ImageToLocal(A),ImageToLocal(B)},
				ESlateDrawEffect::None,Visuals->GridColor,true,Visuals->GridThickness*Scale);
		};
		for(float Step=0.f;Step<=Map->ImageSize.X;Step+=Visuals->GridSpacing) Line({Step,0.f},{Step,float(Map->ImageSize.Y)});
		for(float Step=0.f;Step<=Map->ImageSize.Y;Step+=Visuals->GridSpacing) Line({0.f,Step},{float(Map->ImageSize.X),Step});
	}
	Layer+=2;
	if (!Map->Zones.IsEmpty())
	{
		// 진행 중인 의뢰 대상이 있는 구역은 원으로, 모든 구역은 이름으로 그린다. 표식보다 아래 층이다.
		TSet<FName> ActiveTargets;
		if (const UPDMapQuestPage* Quests=Screen().QuestPage)
			for (const FPDMapQuestEntry& Entry : Quests->GetQuestEntries()) ActiveTargets.Append(Entry.ActiveTargets);
		FVector2D PixelA,PixelB;
		const float PixelsPerCm=Map->WorldToImage({0.,0.},PixelA) && Map->WorldToImage({10000.,0.},PixelB)
			? static_cast<float>(FVector2D::Distance(PixelA,PixelB)/10000.) : 0.f;
		const FLinearColor Tint=InWidgetStyle.GetColorAndOpacityTint();
		for (const FPDMapZone& Zone : Map->Zones)
		{
			FVector2D Center;
			if (Zone.Radius<=0.f || PixelsPerCm<=0.f || !Zone.QuestTargets.ContainsByPredicate([&](FName Target){ return ActiveTargets.Contains(Target); })
				|| !WorldToLocal(Zone.Center,Center)) continue;
			const float Radius=Zone.Radius*PixelsPerCm*GetScale();
			const auto Circle=[&](float RingRadius,const FLinearColor& Color,float Thickness)
			{
				TArray<FVector2f> Points;
				constexpr int32 Segments=64;
				Points.Reserve(Segments+1);
				for (int32 Index=0;Index<=Segments;++Index)
				{
					float Sin,Cos;
					FMath::SinCos(&Sin,&Cos,UE_TWO_PI*Index/Segments);
					Points.Add(FVector2f(Center)+FVector2f(Cos,Sin)*RingRadius);
				}
				FSlateDrawElement::MakeLines(OutDrawElements,Layer,AllottedGeometry.ToPaintGeometry(),MoveTemp(Points),ESlateDrawEffect::None,Color,true,Thickness);
			};
			if (Visuals->QuestZoneFillAlpha>0.f)
			{
				FLinearColor Fill=Visuals->QuestZoneColor*Tint;
				Fill.A=Visuals->QuestZoneFillAlpha*Tint.A;
				const FVector2D Size(Radius*2.f);
				FSlateDrawElement::MakeBox(OutDrawElements,Layer,AllottedGeometry.ToPaintGeometry(Size,FSlateLayoutTransform(Center-Size*.5)),
					&ZoneFillBrush,ESlateDrawEffect::None,Fill);
			}
			Circle(Radius,Visuals->QuestZoneColor*Tint,FMath::Max(1.f,Visuals->QuestZoneThickness*Scale));
		}
		const FPDMapLabelStyle& LabelStyle=Visuals->ZoneLabel;
		FSlateFontInfo Font=LabelStyle.Font.FontObject ? LabelStyle.Font : Visuals->Extraction.Label.Font;
		if (LabelStyle.bVisible && Font.FontObject && FSlateApplication::IsInitialized())
		{
			Font.Size*=Scale;
			const auto Measure=FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			for (const FPDMapZone& Zone : Map->Zones)
			{
				FVector2D Center;
				if (Zone.Name.IsEmpty() || !WorldToLocal(Zone.Center,Center)) continue;
				const FVector2D TextSize=Measure->Measure(Zone.Name,Font);
				const FVector2D Position=Center+LabelStyle.Offset*Scale-TextSize*LabelStyle.Alignment;
				if (LabelStyle.ShadowColor.A>0.f)
					FSlateDrawElement::MakeText(OutDrawElements,Layer+1,AllottedGeometry.ToPaintGeometry(FVector2D(1),
						FSlateLayoutTransform(Position+LabelStyle.ShadowOffset*Scale)),Zone.Name,Font,ESlateDrawEffect::None,LabelStyle.ShadowColor*Tint);
				FSlateDrawElement::MakeText(OutDrawElements,Layer+2,AllottedGeometry.ToPaintGeometry(FVector2D(1),
					FSlateLayoutTransform(Position)),Zone.Name,Font,ESlateDrawEffect::None,LabelStyle.Color*Tint);
			}
		}
		Layer+=3;
	}
	const UWorld* World=Screen().GetWorld();
	const APlayerController* Controller=Screen().GetOwningPlayer();
	const APlayerState* Viewer=Controller ? Controller->PlayerState.Get() : nullptr;
	const auto LocalColor=PDMapUI::PingColor(World,Viewer);
	const auto* Raid=World ? World->GetGameState<APDRaidGameState>() : nullptr;
	if (Raid && Viewer)
		for (const auto& Position : Raid->GetRaidMapPositions())
		{
			FVector2D Center;
			if (!ProjectTeammate(Position,Viewer,Center)) continue;
			if (Position.LifeState == EPDLifeState::Alive)
				DrawMarker(Layer,Visuals->Teammate,Center,PDMapUI::Initial(Position.PlayerState),PDMapUI::PingColor(World,Position.PlayerState),false);
			else
				DrawMarker(Layer,Position.LifeState == EPDLifeState::Dead ? Visuals->DeadTeammate : Visuals->DownedTeammate,Center,
					FText::GetEmpty(),PDMapUI::PingColor(World,Position.PlayerState),false);
		}
	Layer+=4;
	for (const auto& WeakPoint : ExtractionPoints)
	{
		const auto* Point=WeakPoint.Get();FVector2D Center;
		if (Point && WorldToLocal(FVector2D(Point->GetActorLocation()),Center))
		{
			const FText Label = Point->ExitDisplayName.IsEmpty() ? FText::FromName(Point->ExitId) : Point->ExitDisplayName;
			DrawMarker(Layer,Visuals->Extraction,Center,Label,LocalColor,false);
		}
	}
	Layer+=4;
	TArray<FPDMapPing> Pings;
	if (const auto* State=APDMapPingState::Find(World)) State->GetCurrentPings(Pings);
	for (const auto& Ping : Pings)
	{
		FVector2D Center;
		if (WorldToLocal(FVector2D(Ping.Location),Center))
			DrawMarker(Layer,Visuals->Ping,Center,PDMapUI::Initial(Ping.Owner),PDMapUI::PingColor(World,Ping.Owner),Ping.Owner==Viewer);
	}
	Layer+=4;
	FVector ViewLocation=FVector::ZeroVector;FRotator ViewRotation=FRotator::ZeroRotator;
	if (Controller) Controller->GetPlayerViewPoint(ViewLocation,ViewRotation);
	if (const APawn* Pawn=Controller ? Controller->GetPawn() : nullptr) ViewLocation=Pawn->GetActorLocation();
	FVector2D PlayerCenter;
	if (Controller && WorldToLocal(FVector2D(ViewLocation),PlayerCenter))
	{
		const FVector2D Forward=RotateToDisplay(Map->WorldDirectionToImage({FMath::Cos(FMath::DegreesToRadians(ViewRotation.Yaw)),FMath::Sin(FMath::DegreesToRadians(ViewRotation.Yaw))}));
		DrawMarker(Layer,Visuals->Player,PlayerCenter,PDMapUI::Initial(Viewer),LocalColor,true,FMath::Atan2(Forward.Y,Forward.X));
		Layer+=4;
		DrawMarker(Layer,Visuals->PlayerCenter,PlayerCenter,FText::GetEmpty(),LocalColor,true);
		// Two expanding rings around my arrow when the map opens, so I find myself on the overview at a glance.
		const double RingAge=PlayerHighlightStart>=0.0 ? FPlatformTime::Seconds()-PlayerHighlightStart : -1.0;
		if (RingAge>=0.0 && RingAge<PDMapScreen::PlayerHighlightSeconds)
		{
			for (int32 Ring=0;Ring<2;++Ring)
			{
				const float Phase=FMath::Frac(static_cast<float>(RingAge/PDMapScreen::PlayerRingPeriod)+Ring*.5f);
				const float Radius=FMath::Lerp(14.f,58.f,Phase)*Scale;
				const float Fade=1.f-FMath::Clamp(static_cast<float>(RingAge/PDMapScreen::PlayerHighlightSeconds),0.f,1.f);
				FLinearColor Color=LocalColor*InWidgetStyle.GetColorAndOpacityTint();
				Color.A*=(1.f-Phase)*FMath::Min(1.f,Fade*3.f);
				TArray<FVector2f> Points;
				Points.Reserve(PDMapScreen::PlayerRingSegments+1);
				for (int32 Index=0;Index<=PDMapScreen::PlayerRingSegments;++Index)
				{
					float Sin,Cos;
					FMath::SinCos(&Sin,&Cos,UE_TWO_PI*Index/PDMapScreen::PlayerRingSegments);
					Points.Add(FVector2f(PlayerCenter)+FVector2f(Cos,Sin)*Radius);
				}
				FSlateDrawElement::MakeLines(OutDrawElements,Layer+1,AllottedGeometry.ToPaintGeometry(),MoveTemp(Points),
					ESlateDrawEffect::None,Color,true,2.5f*Scale);
			}
		}
	}
	Layer+=4;
	if (Raid && Viewer && Raid->HasMatchStarted() && !Raid->HasMatchEnded())
	{
		for (TActorIterator<APDCaveChargePoint> It(Screen().GetWorld()); It; ++It)
		{
			const auto& Point = **It;
			FVector2D Center;
			if (!Point.ShouldShowOnMap(Viewer) || !WorldToLocal(FVector2D(Point.GetActorLocation()), Center)) continue;
			FText Label = Point.GetEntranceName();
			if (Point.GetTargetId() == FName(TEXT("Carcass_CaveCharge_A")))
				Label = FText::Format(NSLOCTEXT("PADO.CaveCharge", "West", "{0} · 서쪽"), Label);
			else if (Point.GetTargetId() == FName(TEXT("Carcass_CaveCharge_B")))
				Label = FText::Format(NSLOCTEXT("PADO.CaveCharge", "East", "{0} · 동쪽"), Label);
			DrawMarker(Layer, Point.IsInstalled() ? Visuals->InstalledCaveCharge : Visuals->CaveCharge,
				Center, Label, LocalColor, false);
		}
	}
	Layer+=4;
	OutDrawElements.PopClip();
	return Layer+4;
}
