// Copyright PADO. All Rights Reserved.
#include "UI/Map/PDMapScreenWidget.h"

#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/CanvasPanelSlot.h"
#include "Layout/ArrangedChildren.h"
#include "Components/NativeWidgetHost.h"
#include "Widgets/SLeafWidget.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "Map/PDMapData.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UI/Map/PDMapStyle.h"
#include "UI/PDUISettings.h"

namespace
{
	// Ask Slate to arrange the authored tree for this frame. Reading cached child
	// geometry lags a resize; reimplementing panel layout ignores designer changes.
	bool FindArrangedGeometry(const SWidget& Root,const FGeometry& Geometry,const SWidget& Target,FGeometry& Result)
	{
		if (&Root==&Target) {Result=Geometry;return true;}
		FArrangedChildren Children(EVisibility::Visible);
		Root.ArrangeChildren(Geometry,Children);
		for (int32 Index=0;Index<Children.Num();++Index)
		{
			const auto& Child=Children[Index];
			if (FindArrangedGeometry(Child.Widget.Get(),Child.Geometry,Target,Result)) return true;
		}
		return false;
	}
	bool ResolveAuthoredGeometry(const UUserWidget& Screen,const UWidget* Widget,const FGeometry& Geometry,FGeometry& Result)
	{
		const auto Root=Screen.GetCachedWidget();
		const auto Target=Widget ? Widget->GetCachedWidget() : nullptr;
		return Root.IsValid() && Target.IsValid() && FindArrangedGeometry(*Root,Geometry,*Target,Result);
	}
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
	SetIsFocusable(true);
	SetClipping(EWidgetClipping::ClipToBounds);
}

TSharedRef<SWidget> UPDMapScreenWidget::RebuildWidget()
{
	PDUIAuthored::Install(*this,TEXT("/Game/PADO/UI/Map/WBP_MapScreen.WBP_MapScreen_C"));
	// Native callers install the same WBP tree and use its style selection as well.
	// Blueprint instances keep their own authored selection, including an intentionally empty one.
	if (!MapStyle && !GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint))
		if (const auto* Authored=LoadClass<UPDMapScreenWidget>(nullptr,TEXT("/Game/PADO/UI/Map/WBP_MapScreen.WBP_MapScreen_C")))
			MapStyle=Authored->GetDefaultObject<UPDMapScreenWidget>()->MapStyle;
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
	PD_MAP_BIND(LegendPanel,UWidget);
	PD_MAP_BIND(Button_ToggleQuests,UButton);
	PD_MAP_BIND(Button_ToggleLegend,UButton);
	PD_MAP_BIND(Button_CenterOnPlayer,UButton);
	PD_MAP_BIND(Button_ShowEntireMap,UButton);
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
	if (Button_ToggleQuests) Button_ToggleQuests->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleQuests);
	if (Button_ToggleLegend) Button_ToggleLegend->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleLegend);
	if (Button_CenterOnPlayer) Button_CenterOnPlayer->OnClicked.AddUniqueDynamic(this, &ThisClass::CenterOnPlayer);
	if (Button_ShowEntireMap) Button_ShowEntireMap->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowEntireMap);
	ResetOpeningView();
}

void UPDMapScreenWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	QuestPage->Open();
	ResetOpeningView();
}

void UPDMapScreenWidget::ResetOpeningView()
{
	if (QuestPanel) QuestPanel->SetVisibility(ESlateVisibility::Collapsed);
	if (LegendPanel) LegendPanel->SetVisibility(ESlateVisibility::Collapsed);
	RefreshPanelControls();
	bApplyOpeningViewOnNextTick = true;
}

void UPDMapScreenWidget::RefreshPanelControls()
{
	if (auto* Label = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("Text_ToggleQuests"))))
		Label->SetText(PDMapUI::Text(QuestPanel && QuestPanel->IsVisible() ? TEXT("Quest.Hide") : TEXT("Quest.Show")));
	if (auto* Label = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("Text_ToggleLegend"))))
		Label->SetText(PDMapUI::Text(LegendPanel && LegendPanel->IsVisible() ? TEXT("Map.HideLegend") : TEXT("Map.ShowLegend")));
	const bool bHasMap = Viewport->GetMap() != nullptr;
	if (Button_CenterOnPlayer) Button_CenterOnPlayer->SetIsEnabled(bHasMap && GetOwningPlayer());
	if (Button_ShowEntireMap) Button_ShowEntireMap->SetIsEnabled(bHasMap);
}

void UPDMapScreenWidget::ToggleQuests()
{
	if (QuestPanel) QuestPanel->SetVisibility(QuestPanel->IsVisible() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	RefreshPanelControls();
}

void UPDMapScreenWidget::ToggleLegend()
{
	if (LegendPanel) LegendPanel->SetVisibility(LegendPanel->IsVisible() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	RefreshPanelControls();
}

void UPDMapScreenWidget::CenterOnPlayer()
{
	bApplyOpeningViewOnNextTick = false;
	Viewport->FocusOnPlayer();
	Viewport->StartPlayerHighlight();
}

void UPDMapScreenWidget::ShowEntireMap()
{
	bApplyOpeningViewOnNextTick = false;
	Viewport->ShowEntireMap();
}

void UPDMapScreenWidget::NativeOnDeactivated()
{
	if (!bApplyOpeningViewOnNextTick) Viewport->SaveView();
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
	if (bApplyOpeningViewOnNextTick)
	{
		// 처음 열면 출구가 다 보이는 전체 지도, 그다음부터는 마지막으로 보던 화면이다. 내 위치는 잠깐 원으로 강조한다.
		if (!Viewport->RestoreView()) Viewport->ShowEntireMap();
		Viewport->StartPlayerHighlight();
		bApplyOpeningViewOnNextTick = false;
	}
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
	if (!QuestPanel || !QuestPanel->IsVisible()) return false;
	FBox2D Bounds;
	if (ResolveCanvasArea(QuestPanel,Geometry,Bounds)) return Bounds.IsInsideOrOn(Geometry.AbsoluteToLocal(ScreenPosition));
	return QuestPanel->GetCachedGeometry().IsUnderLocation(ScreenPosition);
}

float UPDMapScreenWidget::GetDesignScale(const FGeometry& Geometry) const
{
	FGeometry Composition;
	return ResolveAuthoredGeometry(*this,GetWidgetFromName(TEXT("MapComposition")),Geometry,Composition)
		? Composition.GetAccumulatedLayoutTransform().GetScale()/FMath::Max(Geometry.GetAccumulatedLayoutTransform().GetScale(),UE_SMALL_NUMBER)
		: 1.f;
}

bool UPDMapScreenWidget::ResolveCanvasArea(const UWidget* Widget,const FGeometry& Geometry,FBox2D& Bounds) const
{
	FGeometry Arranged;
	if (!ResolveAuthoredGeometry(*this,Widget,Geometry,Arranged)) return false;
	Bounds=FBox2D(Geometry.AbsoluteToLocal(Arranged.LocalToAbsolute(FVector2D::ZeroVector)),
		Geometry.AbsoluteToLocal(Arranged.LocalToAbsolute(Arranged.GetLocalSize())));
	return true;
}

void UPDMapScreenWidget::UpdateOutsideBlur(const FGeometry& Geometry)
{
	FBox2D Window;
	if (!ResolveCanvasArea(GetWidgetFromName(TEXT("MapWindow")),Geometry,Window)) return;
	if (const UPDMapData* Map=GetMap())
	{
		// Leave only the part of the window the map image covers unblurred, so panning past an edge shows blur.
		FBox2D Image(ForceInit);
		for (const FVector2D Corner : {FVector2D::ZeroVector,FVector2D(Map->ImageSize.X,0),FVector2D(0,Map->ImageSize.Y),FVector2D(Map->ImageSize)})
			Image+=ImageToLocal(Corner);
		Window.Min=Window.Min.ComponentMax(Image.Min);
		Window.Max=Window.Max.ComponentMin(Image.Max).ComponentMax(Window.Min);
	}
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
	if (!HasTextInputFocus() && (Key == GetDefault<UPDUISettings>()->MapKey || Key == EKeys::Tab))
	{
		if (!InKeyEvent.IsRepeat()) RequestBack();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

bool UPDMapScreenWidget::HandleScreenBackAction()
{
	DeactivateWidget();
	return true;
}
