// Copyright PADO. All Rights Reserved.
#include "UI/Map/PDMapScreenWidget.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/PDUISettings.h"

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
	PD_MAP_BIND(Button_MapTab,UButton);
	PD_MAP_BIND(Button_QuestTab,UButton);
	PD_MAP_BIND(Selected_MapTab,UWidget);
	PD_MAP_BIND(Selected_QuestTab,UWidget);
	PD_MAP_BIND(QuestScrollBox,UScrollBox);
	PD_MAP_BIND(QuestList,UVerticalBox);
	PD_MAP_BIND(QuestEntryTemplate,UBorder);
	PD_MAP_BIND(ObjectiveTemplate,UCommonTextBlock);
	PD_MAP_BIND(ObjectiveRowTemplate,UBorder);
	PD_MAP_BIND(QuestPanel,UWidget);
#undef PD_MAP_BIND
	if (!bControlsBound && Button_MapTab && Button_QuestTab)
	{
		Button_MapTab->OnClicked.AddUniqueDynamic(this,&ThisClass::HandleMapTabClicked);
		Button_QuestTab->OnClicked.AddUniqueDynamic(this,&ThisClass::HandleQuestTabClicked);
		bControlsBound=true;
	}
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
	SelectTab(false);
}

void UPDMapScreenWidget::SelectTab(const bool bQuests)
{
	bQuestTab = bQuests;
	Viewport->CancelDrag();
	if (BodySwitcher) BodySwitcher->SetActiveWidgetIndex(0);
	if (Text_Hint) Text_Hint->SetText(PDMapUI::Text(TEXT("Map.CombinedHint")));
	if (Selected_MapTab) Selected_MapTab->SetVisibility(bQuests?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
	if (Selected_QuestTab) Selected_QuestTab->SetVisibility(bQuests?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
}

void UPDMapScreenWidget::HandleMapTabClicked() { SelectTab(false); }
void UPDMapScreenWidget::HandleQuestTabClicked() { SelectTab(true); }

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
	if (const auto* Layout=Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr)
	{
		const auto Anchors=Layout->GetAnchors(); const auto Offsets=Layout->GetOffsets();
		const FVector2D Allotted=Geometry.GetLocalSize();
		FVector2D Whole=Allotted; float Scale=1.f;
		// The saved design size also drives the WBP ScaleBox. Resolve in this paint's
		// coordinates instead of borrowing child geometry from a previous window/DPI.
		if (const auto* Reference=Cast<USizeBox>(GetWidgetFromName(TEXT("Size_MapDesign"))))
		{
			const FVector2D Design(Reference->GetWidthOverride(),Reference->GetHeightOverride());
			if (Design.X>0 && Design.Y>0) { Whole=Design; Scale=FMath::Min(Allotted.X/Design.X,Allotted.Y/Design.Y); }
		}
		const FVector2D Span=Whole*(FVector2D(Anchors.Maximum)-FVector2D(Anchors.Minimum));
		const FVector2D Size(Anchors.IsStretchedHorizontal()?Span.X-Offsets.Left-Offsets.Right:Offsets.Right,
			Anchors.IsStretchedVertical()?Span.Y-Offsets.Top-Offsets.Bottom:Offsets.Bottom);
		const FVector2D Origin=(Allotted-Whole*Scale)*.5f+
			(Whole*FVector2D(Anchors.Minimum)+FVector2D(Offsets.Left,Offsets.Top)-Size*FVector2D(Layout->GetAlignment()))*Scale;
		Bounds=FBox2D(Origin,Origin+Size*Scale);return true;
	}
	return false;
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

int32 UPDMapScreenWidget::NativePaint(const FPaintArgs& Args,const FGeometry& AllottedGeometry,const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,int32 LayerId,const FWidgetStyle& InWidgetStyle,bool bParentEnabled) const
{
	const int32 BaseLayer=Super::NativePaint(Args,AllottedGeometry,MyCullingRect,OutDrawElements,LayerId,InWidgetStyle,bParentEnabled);
	return Viewport->Paint(AllottedGeometry, OutDrawElements, BaseLayer, InWidgetStyle);
}
