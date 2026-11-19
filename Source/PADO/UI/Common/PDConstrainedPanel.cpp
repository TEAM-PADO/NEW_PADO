// Copyright PADO. All Rights Reserved.
#include "UI/Common/PDConstrainedPanel.h"
#include "Components/PanelSlot.h"
#include "Layout/ArrangedChildren.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"

class SPDConstrainedPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPDConstrainedPanel) {} SLATE_END_ARGS()
	void Construct(const FArguments&) { SetCanTick(false); }
	void SetContent(const TSharedRef<SWidget>& Content) { ChildSlot[Content]; }
	void Configure(FVector2D InMaximum, FMargin InPadding, FVector2D InAlignment)
	{
		Maximum = InMaximum; Padding = InPadding; Alignment = InAlignment;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
	virtual FVector2D ComputeDesiredSize(float) const override
	{
		const FVector2D Desired = ChildSlot.GetWidget()->GetDesiredSize();
		return FVector2D(Maximum.X > 0 ? FMath::Min(Desired.X, Maximum.X) : Desired.X,
			Maximum.Y > 0 ? FMath::Min(Desired.Y, Maximum.Y) : Desired.Y) + Padding.GetDesiredSize();
	}
	virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Children) const override
	{
		const TSharedRef<SWidget>& Child = ChildSlot.GetWidget();
		if (!Children.Accepts(Child->GetVisibility())) return;
		const FVector2D Size = UPDConstrainedPanel::ConstrainSize(Geometry.GetLocalSize(), Maximum, Padding);
		const FVector2D Free = Geometry.GetLocalSize() - Padding.GetDesiredSize() - Size;
		const FVector2D Position = FVector2D(Padding.Left, Padding.Top) +
			FVector2D(FMath::Max(0., Free.X) * FMath::Clamp(Alignment.X, 0., 1.),
				FMath::Max(0., Free.Y) * FMath::Clamp(Alignment.Y, 0., 1.));
		Children.AddWidget(Geometry.MakeChild(Child, Size, FSlateLayoutTransform(Position)));
	}
private:
	FVector2D Maximum = FVector2D::ZeroVector;
	FMargin Padding;
	FVector2D Alignment = FVector2D(.5, .5);
};

FVector2D UPDConstrainedPanel::ConstrainSize(FVector2D Available, FVector2D Maximum, const FMargin& Margin)
{
	Available -= Margin.GetDesiredSize();
	return FVector2D(FMath::Max(0., Maximum.X > 0 ? FMath::Min(Available.X, Maximum.X) : Available.X),
		FMath::Max(0., Maximum.Y > 0 ? FMath::Min(Available.Y, Maximum.Y) : Available.Y));
}

TSharedRef<SWidget> UPDConstrainedPanel::RebuildWidget()
{
	SAssignNew(Panel, SPDConstrainedPanel);
	if (GetContent()) Panel->SetContent(GetContent()->TakeWidget());
	Panel->Configure(MaximumSize, Padding, ContentAlignment);
	return Panel.ToSharedRef();
}

void UPDConstrainedPanel::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	if (Panel) Panel->Configure(MaximumSize, Padding, ContentAlignment);
}

void UPDConstrainedPanel::OnSlotAdded(UPanelSlot* InSlot)
{
	if (Panel && InSlot->Content) Panel->SetContent(InSlot->Content->TakeWidget());
}

void UPDConstrainedPanel::OnSlotRemoved(UPanelSlot*)
{
	if (Panel) Panel->SetContent(SNullWidget::NullWidget);
}

void UPDConstrainedPanel::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Panel.Reset();
}
