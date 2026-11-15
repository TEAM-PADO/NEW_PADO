// Copyright PADO. All Rights Reserved.
#include "UI/Common/PDAuthoredButtonAccent.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"

void UPDAuthoredButtonAccent::BindAll(UUserWidget& Widget,TArray<TObjectPtr<UPDAuthoredButtonAccent>>& Bindings)
{
	for (const auto& Binding:Bindings) if(Binding) Binding->Shutdown();
	Bindings.Reset();
	if (!Widget.WidgetTree) return;
	Widget.WidgetTree->ForEachWidget([&](UWidget* Child)
	{
		auto* Control=Cast<UButton>(Child);if(!Control)return;
		const FName Image(*FString::Printf(TEXT("FX_%s"),*Control->GetName()));
		if(!Widget.GetWidgetFromName(Image))return;
		auto* Binding=NewObject<UPDAuthoredButtonAccent>(&Widget);
		Binding->Owner=&Widget;Binding->Button=Control;Binding->Motion.ImageName=Image;
		PDUIAccent::UseSurfaceGeometry(Widget,Image);
		Control->OnHovered.AddDynamic(Binding,&ThisClass::Hovered);
		Control->OnUnhovered.AddDynamic(Binding,&ThisClass::Unhovered);
		Bindings.Add(Binding);
	});
}
int32 UPDAuthoredButtonAccent::Paint(const FGeometry& Root,FSlateWindowElementList& Elements,const int32 Layer,const FWidgetStyle& Style,const bool bEnabled) const
{
	const auto* Widget=Owner.Get();const auto* Control=Button.Get();
	if(!Widget || !Control)return Layer;
	const auto& Surface=Control->IsPressed()?Control->GetStyle().Pressed:Control->IsHovered()?Control->GetStyle().Hovered:Control->GetStyle().Normal;
	return PDUIAccent::PaintSurface(*Widget,Motion.ImageName,Root,Control->GetPaintSpaceGeometry(),Surface,
		Elements,Layer,Style,bEnabled && Control->GetIsEnabled());
}
void UPDAuthoredButtonAccent::Hovered() {if(auto* Widget=Owner.Get())Motion.SetItemState(*Widget,false,true,true);}
void UPDAuthoredButtonAccent::Unhovered() {if(auto* Widget=Owner.Get())Motion.SetItemState(*Widget,false,false,false);}
void UPDAuthoredButtonAccent::Shutdown()
{
	if(auto* Control=Button.Get()){Control->OnHovered.RemoveAll(this);Control->OnUnhovered.RemoveAll(this);}
	if(auto* Widget=Owner.Get())Motion.Reset(*Widget);
	Owner.Reset();Button.Reset();
}
