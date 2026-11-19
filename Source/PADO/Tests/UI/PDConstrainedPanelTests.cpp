// Copyright PADO. All Rights Reserved.
#include "Misc/AutomationTest.h"
#include "UI/Common/PDConstrainedPanel.h"
#include "Components/SizeBox.h"
#include "Layout/ArrangedChildren.h"
#include "Widgets/SWidget.h"
#include "UI/Inventory/PDItemPresentationData.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDConstrainedPanelTest, "PADO.UI.Layout.AvailableSpace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDConstrainedPanelTest::RunTest(const FString&)
{
	auto* Panel = NewObject<UPDConstrainedPanel>();
	Panel->MaximumSize = FVector2D(1440, 820);
	Panel->Padding = FMargin(32);
	auto* Content = NewObject<USizeBox>(Panel);
	Content->SetWidthOverride(4000); Content->SetHeightOverride(2000);
	Panel->SetContent(Content);
	const auto Slate = Panel->TakeWidget();
	Slate->SlatePrepass();
	for (const FVector2D Space : {FVector2D(1920,1080), FVector2D(1920,1080)/1.3,
		FVector2D(1440,1080), FVector2D(2560,1080), FVector2D(40,40)})
	{
		FArrangedChildren Children(EVisibility::Visible);
		Slate->ArrangeChildren(FGeometry::MakeRoot(Space, FSlateLayoutTransform()), Children);
		if (!TestEqual(TEXT("Exactly one content arrangement"), Children.Num(), 1)) continue;
		const FGeometry& Geometry = Children[0].Geometry;
		const FVector2D Size = Geometry.GetLocalSize();
		const FVector2D Position = Geometry.GetAbsolutePosition();
		TestTrue(TEXT("Window does not exceed its authored maximum"), Size.X <= 1440 && Size.Y <= 820);
		TestTrue(TEXT("Window fits available local space without scaling"), Size.X <= FMath::Max(0.,Space.X-64)+.01 && Size.Y <= FMath::Max(0.,Space.Y-64)+.01);
		TestTrue(TEXT("Content is never assigned negative dimensions"), Size.X >= 0 && Size.Y >= 0);
		TestTrue(TEXT("Input geometry has the same unit scale as the screen"), FMath::IsNearlyEqual(Geometry.GetAccumulatedLayoutTransform().GetScale(),1.f));
		if (Space.X >= 64 && Space.Y >= 64)
			TestTrue(TEXT("Window remains centered within screen margins"), (Position + Size*.5).Equals(Space*.5,.01));
	}
	Panel->ReleaseSlateResources(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDItemIconBoundsTest, "PADO.UI.Layout.ItemIconBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDItemIconBoundsTest::RunTest(const FString&)
{
	auto* Image = NewObject<UImage>();
	FSlateBrush Brush; Brush.ImageSize = FVector2D(73,61); Image->SetBrush(Brush);
	auto* Texture = UTexture2D::CreateTransient(256,128);
	PDItemPresentation::SetItemIcon(*Image,Texture);
	TestTrue(TEXT("Binding content preserves the artist's image dimensions"),Image->GetBrush().ImageSize.Equals(FVector2D(73,61)));
	TestTrue(TEXT("Content uses the supplied texture"),Image->GetBrush().GetResourceObject()==Texture);
	PDItemPresentation::SetItemIcon(*Image,nullptr);
	TestTrue(TEXT("Missing content preserves the same design dimensions"),Image->GetBrush().ImageSize.Equals(FVector2D(73,61)));
	TestEqual(TEXT("Missing content cannot show a stale thumbnail"),Image->GetVisibility(),ESlateVisibility::Collapsed);
	return true;
}
#endif
