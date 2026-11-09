#include "UI/NPC/Widget/PDResearchStageButton.h"
#include "UI/NPC/Widget/PDResearchProgressRing.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/WidgetSwitcher.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/PDUITheme.h"
#include "Widgets/SLeafWidget.h"
#include "Rendering/DrawElements.h"

namespace
{
	class SResearchIcon : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SResearchIcon) : _Kind(0), _Color(FLinearColor::White) {}
			SLATE_ATTRIBUTE(int32, Kind)
			SLATE_ARGUMENT(FLinearColor, Color)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args) { Kind = Args._Kind; Color = Args._Color; }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(32); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle&, bool) const override
		{
			const auto Line = [&](std::initializer_list<FVector2D> Path)
			{
				TArray<FVector2D> Points;
				for (const FVector2D& P : Path) Points.Add(P * Geometry.GetLocalSize() / 32.f);
				FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, 2.f);
			};
			switch (Kind.Get())
			{
			case 0: Line({{16,28},{4,16},{3,10},{6,5},{11,4},{16,8},{21,4},{26,5},{29,10},{28,16},{16,28}}); break;
			case 1: Line({{4,4},{28,4},{28,28},{4,28},{4,4}}); Line({{16,9},{16,23}}); Line({{9,16},{23,16}}); break;
			case 2: Line({{11,2},{21,2}}); Line({{16,2},{16,6}}); Line({{16,6},{24,9},{28,16},{26,24},{19,29},{11,28},{5,22},{4,15},{8,9},{16,6}}); Line({{16,11},{16,18},{21,15}}); break;
			case 3: Line({{10,28},{10,12},{16,3},{22,12},{22,28},{10,28}}); Line({{10,22},{22,22}}); break;
			case 4: Line({{9,3},{23,6},{20,25},{14,29},{6,27},{9,3}}); Line({{13,8},{11,23}}); Line({{18,9},{16,24}}); break;
			case 5: for (int32 Y : {4,17}) for (int32 X : {4,17}) Line({{double(X),double(Y)},{double(X+10),double(Y)},{double(X+10),double(Y+10)},{double(X),double(Y+10)},{double(X),double(Y)}}); break;
			case 6: Line({{8,10},{24,10},{29,28},{3,28},{8,10}}); Line({{12,10},{12,4},{20,4},{20,10}}); break;
			case 7: Line({{7,27},{11,18},{18,21},{16,28},{7,27}}); Line({{12,15},{13,7},{18,3},{22,5},{22,11},{18,17},{12,15}}); Line({{26,11},{29,16},{26,21}}); break;
			case 8: Line({{4,16},{12,24},{28,6}}); break;
			case 9: Line({{8,14},{8,9},{10,4},{16,2},{22,4},{24,9},{24,14}}); Line({{5,14},{27,14},{27,29},{5,29},{5,14}}); Line({{16,19},{16,24}}); break;
			}
			return Layer;
		}
	private:
		TAttribute<int32> Kind;
		FLinearColor Color;
	};
}

TSharedRef<SWidget> UPDResearchIcon::RebuildWidget()
{
	// Entries can already be mounted when their research kind is configured.
	// Read the current kind when drawing instead of freezing the initial value.
	return SNew(SResearchIcon).Kind(TAttribute<int32>::Create(
		TAttribute<int32>::FGetter::CreateWeakLambda(this, [this] { return Kind; }))).Color(IconColor);
}

void UPDResearchStageButton::NativePreConstruct()
{
	Super::NativePreConstruct();
	SetCursor(EMouseCursor::Hand);
	RefreshStage();
}

void UPDResearchStageButton::NativeOnHovered()
{
	// CommonUI dispatches this on the outer widget before the internal Slate
	// button's IsHovered() updates. Use the event state for the authored switcher.
	bPointerHovered = true;
	Super::NativeOnHovered();
	RefreshStage();
}

void UPDResearchStageButton::NativeOnUnhovered()
{
	bPointerHovered = false;
	Super::NativeOnUnhovered();
	RefreshStage();
}

void UPDResearchStageButton::SetStageState(bool bCompleted, bool bInSelected, bool bNext)
{
	bComplete = bCompleted;
	bHighlighted = bInSelected;
	bAvailable = bNext;
	RefreshStage();
}

void UPDResearchStageButton::RefreshStage()
{
	if (auto* Ring = Cast<UPDResearchProgressRing>(GetWidgetFromName(TEXT("OrbitProgress")))) Ring->SetFocused(bHighlighted || bPointerHovered);
	if (!StageStates) return;
	StageStates->SetActiveWidgetIndex(bHighlighted ? 3 : bPointerHovered ? 4 : bComplete ? 2 : bAvailable ? 1 : 0);
	for (const TCHAR* State : {TEXT("Locked"),TEXT("Available"),TEXT("Complete"),TEXT("Selected"),TEXT("Hovered")})
	{
		if (UWidget* Icon = GetWidgetFromName(FName(*FString::Printf(TEXT("Stage%sCheck"), State))))
			Icon->SetVisibility(bComplete ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		if (UWidget* Icon = GetWidgetFromName(FName(*FString::Printf(TEXT("Stage%sLock"), State))))
			Icon->SetVisibility(!bComplete && !bAvailable ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
}

void UPDResearchStageButton::SetTrackProgress(int32 Completed, int32 Maximum)
{
	if (auto* Ring = Cast<UPDResearchProgressRing>(GetWidgetFromName(TEXT("OrbitProgress")))) Ring->SetProgress(Completed, Maximum);
}
