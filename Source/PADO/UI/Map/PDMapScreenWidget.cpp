// Copyright PADO. All Rights Reserved.
#include "UI/Map/PDMapScreenWidget.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/NativeWidgetHost.h"
#include "Widgets/SLeafWidget.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/PDUISettings.h"

namespace
{
	/** A real child paint layer: the authored quest/legend siblings render above it. */
	class SPDMapDrawing final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPDMapDrawing) {} SLATE_ARGUMENT(UPDMapScreenWidget*, Screen) SLATE_ARGUMENT(UPDMapViewport*, Viewport) SLATE_END_ARGS()
		void Construct(const FArguments& Args) { Owner=Args._Screen; Viewport=Args._Viewport; SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
		virtual int32 OnPaint(const FPaintArgs&,const FGeometry&,const FSlateRect&,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool) const override
		{
			// Slate caches the root's current paint geometry before visiting its children.
			return Owner.IsValid() && Viewport.IsValid() ? Viewport->Paint(Owner->GetPaintSpaceGeometry(),Elements,Layer,Style) : Layer;
		}
	private:
		TWeakObjectPtr<UPDMapScreenWidget> Owner;
		TWeakObjectPtr<UPDMapViewport> Viewport;
	};
}

UPDMapScreenWidget::UPDMapScreenWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Viewport = CreateDefaultSubobject<UPDMapViewport>(TEXT("MapViewportBehavior"));
	QuestPage = CreateDefaultSubobject<UPDMapQuestPage>(TEXT("QuestPage"));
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
	PD_MAP_BIND(QuestScrollBox,UScrollBox);
	PD_MAP_BIND(QuestList,UVerticalBox);
	PD_MAP_BIND(QuestEntryTemplate,UBorder);
	PD_MAP_BIND(ObjectiveTemplate,UCommonTextBlock);
	PD_MAP_BIND(ObjectiveRowTemplate,UBorder);
	PD_MAP_BIND(QuestPanel,UWidget);
#undef PD_MAP_BIND
	if (auto* Host=Cast<UNativeWidgetHost>(GetWidgetFromName(TEXT("MapDrawing"))))
		Host->SetContent(SNew(SPDMapDrawing).Screen(this).Viewport(Viewport.Get()));
	return Super::RebuildWidget();
}

void UPDMapScreenWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 내 화살표와 핑은 매 프레임 움직일 수 있다.
	ForceVolatile(true);
	SetVisibility(ESlateVisibility::Visible);
	Viewport->Initialize();
	QuestPage->Open();
	if (BodySwitcher) BodySwitcher->SetActiveWidgetIndex(0);
	if (Text_Hint) Text_Hint->SetText(PDMapUI::Text(TEXT("Map.Hint")));
}

void UPDMapScreenWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	QuestPage->Open();
}

void UPDMapScreenWidget::NativeOnDeactivated()
{
	QuestPage->Close();
	Viewport->CancelDrag();
	Super::NativeOnDeactivated();
}

void UPDMapScreenWidget::NativeDestruct()
{
	QuestPage->Close();
	Viewport->CancelDrag();
	Super::NativeDestruct();
}

void UPDMapScreenWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Viewport->UpdateMapGeometry(MyGeometry);
	Viewport->ClampView();
	UpdateOutsideBlur(MyGeometry);
	QuestPage->RefreshSources();
	// 레이드가 끝나면 지도도 닫는다(캠프에는 지도가 없다).
	const APDRaidGameState* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	if (IsActivated() && (!Raid || Raid->HasMatchEnded())) DeactivateWidget();
}

FVector2D UPDMapScreenWidget::LocalToImage(const FVector2D& Local) const
{
	return Viewport->LocalToImage(Local);
}

FVector2D UPDMapScreenWidget::ImageToLocal(const FVector2D& Pixel) const
{
	return Viewport->ImageToLocal(Pixel);
}

void UPDMapScreenWidget::ZoomAt(const FVector2D& Local, const float Steps)
{
	Viewport->ZoomAt(Local, Steps);
}

void UPDMapScreenWidget::PanBy(const FVector2D& LocalDelta)
{
	Viewport->PanBy(LocalDelta);
}

void UPDMapScreenWidget::HandleRightClick(const FVector2D& Local)
{
	Viewport->HandleRightClick(Local);
}

FReply UPDMapScreenWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return Viewport->OnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UPDMapScreenWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UPDMapScreenWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return Viewport->OnMouseMove(InGeometry, InMouseEvent);
}

FReply UPDMapScreenWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return Viewport->OnMouseButtonUp(InGeometry, InMouseEvent);
}

FReply UPDMapScreenWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (IsInsideQuestArea(InGeometry,InMouseEvent.GetScreenSpacePosition()))
	{
		QuestPage->Scroll(InMouseEvent.GetWheelDelta());
		return FReply::Handled();
	}
	return Viewport->OnMouseWheel(InGeometry, InMouseEvent);
}

bool UPDMapScreenWidget::IsInsideQuestArea(const FGeometry& Geometry,const FVector2D& ScreenPosition) const
{
	if (!QuestPanel) return false;
	FBox2D Bounds;
	if (ResolveCanvasArea(QuestPanel,Geometry,Bounds)) return Bounds.IsInsideOrOn(Geometry.AbsoluteToLocal(ScreenPosition));
	return QuestPanel->GetCachedGeometry().IsUnderLocation(ScreenPosition);
}

bool UPDMapScreenWidget::ResolveCanvasArea(const UWidget* Widget,const FGeometry& Geometry,FBox2D& Bounds) const
{
	if (!Widget) return false;
	const FVector2D Allotted=Geometry.GetLocalSize();
	FVector2D Design=Allotted; float Scale=1.f;
	if (const auto* Reference=Cast<USizeBox>(GetWidgetFromName(TEXT("Size_MapDesign"))))
	{
		const FVector2D Size(Reference->GetWidthOverride(),Reference->GetHeightOverride());
		if (Size.X>0 && Size.Y>0) { Design=Size;Scale=FMath::Min(Allotted.X/Size.X,Allotted.Y/Size.Y); }
	}
	TFunction<bool(const UWidget*,FBox2D&)> Resolve;
	Resolve=[&](const UWidget* Current,FBox2D& Result)
	{
		if (!Current) return false;
		if (Current->GetFName()==TEXT("MapComposition"))
		{
			const FVector2D Origin=(Allotted-Design*Scale)*.5f;
			Result=FBox2D(Origin,Origin+Design*Scale);return true;
		}
		const auto* Parent=Current->GetParent();FBox2D ParentBounds;
		if (!Resolve(Parent,ParentBounds)) return false;
		if (const auto* Border=Cast<UBorder>(Parent))
		{
			const auto Padding=Border->GetPadding();
			ParentBounds.Min+=FVector2D(Padding.Left,Padding.Top)*Scale;
			ParentBounds.Max-=FVector2D(Padding.Right,Padding.Bottom)*Scale;
		}
		if (const auto* Layout=Cast<UCanvasPanelSlot>(Current->Slot))
		{
			const auto Anchors=Layout->GetAnchors();const auto Offsets=Layout->GetOffsets();
			const FVector2D Whole=ParentBounds.GetSize();
			const FVector2D Span=Whole*(FVector2D(Anchors.Maximum)-FVector2D(Anchors.Minimum));
			FVector2D Size(Anchors.IsStretchedHorizontal()?Span.X-(Offsets.Left+Offsets.Right)*Scale:Offsets.Right*Scale,
				Anchors.IsStretchedVertical()?Span.Y-(Offsets.Top+Offsets.Bottom)*Scale:Offsets.Bottom*Scale);
			if (Layout->GetAutoSize())
			{
				const FVector2D Desired=Current->GetDesiredSize()*Scale;
				if (!Anchors.IsStretchedHorizontal() && Desired.X>0) Size.X=Desired.X;
				if (!Anchors.IsStretchedVertical() && Desired.Y>0) Size.Y=Desired.Y;
			}
			const FVector2D Origin=ParentBounds.Min+Whole*FVector2D(Anchors.Minimum)+FVector2D(Offsets.Left,Offsets.Top)*Scale-Size*FVector2D(Layout->GetAlignment());
			Result=FBox2D(Origin,Origin+Size);return true;
		}
		Result=ParentBounds;return true;
	};
	return Resolve(Widget,Bounds);
}

void UPDMapScreenWidget::UpdateOutsideBlur(const FGeometry& Geometry)
{
	FBox2D Window;
	if (!ResolveCanvasArea(GetWidgetFromName(TEXT("MapWindow")),Geometry,Window)) return;
	const FVector2D Size=Geometry.GetLocalSize();
	const FBox2D Regions[]={{{0,0},{Size.X,Window.Min.Y}},{{0,Window.Max.Y},Size},{{0,Window.Min.Y},{Window.Min.X,Window.Max.Y}},{{Window.Max.X,Window.Min.Y},{Size.X,Window.Max.Y}}};
	const TCHAR* Names[]={TEXT("Blur_Top"),TEXT("Blur_Bottom"),TEXT("Blur_Left"),TEXT("Blur_Right")};
	for (int32 Index=0;Index<4;++Index)
		if (auto* Blur=GetWidgetFromName(Names[Index]))
			if (auto* Layout=Cast<UCanvasPanelSlot>(Blur->Slot))
			{
				const auto Anchors=Layout->GetAnchors();
				if (!Layout->GetPosition().Equals(Regions[Index].Min) || !Layout->GetSize().Equals(Regions[Index].GetSize()) ||
					Anchors.Minimum!=FVector2D::ZeroVector || Anchors.Maximum!=FVector2D::ZeroVector)
				{
					Layout->SetAnchors(FAnchors(0,0));Layout->SetPosition(Regions[Index].Min);Layout->SetSize(Regions[Index].GetSize());
				}
			}
}

void UPDMapScreenWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Viewport->ClearDrag();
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
