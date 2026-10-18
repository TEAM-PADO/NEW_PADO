// Copyright PADO. All Rights Reserved.
#include "UI/Common/PDInputKeyWidget.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

namespace PDInputKey
{
 static FText KeyLabel(const FKey& Key)
 {
  // Standard hardware glyph labels, intentionally invariant across UI languages.
  if(Key==EKeys::LeftMouseButton) return FText::AsCultureInvariant(TEXT("LMB"));
  if(Key==EKeys::RightMouseButton) return FText::AsCultureInvariant(TEXT("RMB"));
  if(Key==EKeys::MiddleMouseButton) return FText::AsCultureInvariant(TEXT("MMB"));
  return Key.GetDisplayName(false);
 }
 static FSlateFontInfo Font(float Height)
 {
  return FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), FMath::Max(8,FMath::RoundToInt(Height*.43f)));
 }
 FVector2D Measure(const FText& Label, float Height)
 {
  const float Width = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Label,Font(Height)).X : Height;
  return FVector2D(FMath::Max(Height,Width+Height*.48f),Height);
 }
 FVector2D Measure(const FKey& Key,float Height)
 {
  if(Key==EKeys::LeftMouseButton || Key==EKeys::RightMouseButton || Key==EKeys::MiddleMouseButton)
  {
   float Width=Height*1.7f;
   for(const FKey& MouseKey : {EKeys::LeftMouseButton,EKeys::RightMouseButton,EKeys::MiddleMouseButton}) Width=FMath::Max(Width,float(Measure(KeyLabel(MouseKey),Height).X));
   return FVector2D(Width,Height);
  }
  if(Key==EKeys::SpaceBar) return FVector2D(Height*2.f,Height);
  if(Key==EKeys::Up || Key==EKeys::Down || Key==EKeys::Left || Key==EKeys::Right) return FVector2D(Height,Height);
  return Measure(Key.GetDisplayName(false),Height);
 }
 void Draw(FSlateWindowElementList& Out,int32 Layer,const FGeometry& Geometry,FVector2D Position,const FText& Label,float Height,float Scale,FKey Key)
 {
  const FVector2D Size=Key.IsValid()?Measure(Key,Height):Measure(Label,Height);
  const float Depth=FMath::Max(1.5f,Height*.065f);
  const auto Box=[&](FVector2D P,FVector2D S,FLinearColor C,float Radius)
  {
   const FSlateRoundedBoxBrush Brush(FLinearColor::White,FMath::Min(Radius,float(FMath::Min(S.X,S.Y)*.5)));
   FSlateDrawElement::MakeBox(Out,Layer,Geometry.ToPaintGeometry(S*Scale,FSlateLayoutTransform((Position+P)*Scale)),&Brush,ESlateDrawEffect::None,C);
  };
  const float Radius=Height*.16f;
  const FLinearColor Ink(.012f,.019f,.024f,1.f);
  Box({0,Depth},Size-FVector2D(0,Depth),FLinearColor(.43f,.49f,.53f,1),Radius);
  Box({0,0},Size-FVector2D(0,Depth),FLinearColor(.97f,.98f,1.f,1),Radius);
  if(Key==EKeys::SpaceBar)
  {
   Box({Size.X*.29f,Height*.40f},{Size.X*.42f,Height*.05f},Ink,Height*.02f);
   Box({Size.X*.29f,Height*.31f},{Height*.05f,Height*.12f},Ink,Height*.02f);
   Box({Size.X*.71f-Height*.05f,Height*.31f},{Height*.05f,Height*.12f},Ink,Height*.02f);
   return;
  }
  if(Key==EKeys::Up || Key==EKeys::Down || Key==EKeys::Left || Key==EKeys::Right)
  {
   const FVector2D Center=Size*.5f-FVector2D(0,Depth*.5f);
   const FVector2D Direction=Key==EKeys::Up?FVector2D(0,-1):Key==EKeys::Down?FVector2D(0,1):Key==EKeys::Left?FVector2D(-1,0):FVector2D(1,0);
   const FVector2D Side(-Direction.Y,Direction.X);
   const FVector2D Tip=Center+Direction*Height*.20f;
   TArray<FVector2D> Points={Center-Direction*Height*.20f,Tip,Tip-Direction*Height*.14f+Side*Height*.14f,Tip,Tip-Direction*Height*.14f-Side*Height*.14f};
   for(auto& Point:Points) Point=(Position+Point)*Scale;
   FSlateDrawElement::MakeLines(Out,Layer+1,Geometry.ToPaintGeometry(),Points,ESlateDrawEffect::None,Ink,true,FMath::Max(1.2f,Height*.055f)*Scale);
   return;
  }
  FSlateFontInfo F=Font(Height); F.Size=FMath::Max(8,FMath::RoundToInt(F.Size*Scale));
  const FText Text=Key.IsValid()?KeyLabel(Key):Label;
  const FVector2D TextSize=FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text,F)/Scale;
  FSlateDrawElement::MakeText(Out,Layer+1,Geometry.ToPaintGeometry(FVector2D(1),FSlateLayoutTransform((Position+(Size-FVector2D(0,Depth)-TextSize)*.5f)*Scale)),Text,F,ESlateDrawEffect::None,Ink);
 }
}
class SPDInputKey : public SLeafWidget
{
public:
 SLATE_BEGIN_ARGS(SPDInputKey) {} SLATE_END_ARGS()
 void Construct(const FArguments&) {}
 FKey Key; float Height=26.f;
 virtual FVector2D ComputeDesiredSize(float) const override {return PDInputKey::Measure(Key,Height);}
 virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool) const override
 {PDInputKey::Draw(Out,Layer,G,FVector2D::ZeroVector,Key.GetDisplayName(false),Height,1.f,Key);return Layer+1;}
};
TSharedRef<SWidget> UPDInputKeyWidget::RebuildWidget(){ KeyWidget=SNew(SPDInputKey);SynchronizeProperties();return KeyWidget.ToSharedRef(); }
void UPDInputKeyWidget::SetKey(FKey InKey){Key=InKey;SynchronizeProperties();}
void UPDInputKeyWidget::SynchronizeProperties(){Super::SynchronizeProperties();if(KeyWidget){KeyWidget->Key=Key;KeyWidget->Height=IconHeight;KeyWidget->Invalidate(EInvalidateWidgetReason::Layout|EInvalidateWidgetReason::Paint);}}
void UPDInputKeyWidget::ReleaseSlateResources(bool b){Super::ReleaseSlateResources(b);KeyWidget.Reset();}
