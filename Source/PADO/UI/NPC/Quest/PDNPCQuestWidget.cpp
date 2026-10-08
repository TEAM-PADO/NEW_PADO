#include "UI/NPC/Quest/PDNPCQuestWidget.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"

namespace { FText QuestText(const TCHAR* Key) { return UPDQuestViewModel::Text(Key); } }

TSharedRef<SWidget> UPDNPCQuestWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		Body = WidgetTree->ConstructWidget<UVerticalBox>();
		WidgetTree->RootWidget = Body;
	}
	return Super::RebuildWidget();
}

void UPDNPCQuestWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Player = GetOwningLocalPlayer())
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) ViewModel = UI->FindOrCreateViewModel<UPDQuestViewModel>();
	if (ViewModel)
		ViewModel->AddFieldValueChangedDelegate(UPDQuestViewModel::FFieldNotificationClassDescriptor::PresentationRevision,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleStateChanged));
	RefreshPresentation();
}

void UPDNPCQuestWidget::NativeDestruct()
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UPDNPCQuestWidget::HandleStateChanged(UObject*, UE::FieldNotification::FFieldId) { RefreshPresentation(); }

UCommonTextBlock* UPDNPCQuestWidget::AddText(UVerticalBox* Parent, FText Value, bool bMuted, bool bTitle)
{
	auto* Text = WidgetTree->ConstructWidget<UCommonTextBlock>();
	Text->SetText(Value);
	Text->SetAutoWrapText(true);
	const auto* Theme = UPDUITheme::Resolve(this);
	auto Font = Theme->BodyFont.FontObject ? Theme->BodyFont : Text->GetFont();
	if (bTitle && Theme->TitleFont.FontObject) Font = Theme->TitleFont;
	Font.Size = bTitle ? Theme->TitleFontSize : Theme->BodyFontSize;
	Text->SetFont(Font);
	Text->SetColorAndOpacity(bMuted ? Theme->Muted : Theme->Foreground);
	Parent->AddChildToVerticalBox(Text)->SetPadding(FMargin(0, 0, 0, 16));
	return Text;
}

void UPDNPCQuestWidget::RefreshPresentation()
{
	if (!Body) return;
	Body->ClearChildren();
	if (bTestMode) AddText(Body, QuestText(TEXT("Test.Mode")), true);
	if (!ViewModel || !ViewModel->bKnown)
	{
		AddText(Body, ViewModel && !ViewModel->StatusText.IsEmpty() ? ViewModel->StatusText : QuestText(TEXT("Status.Pending")));
		return;
	}
	const auto& State = ViewModel->Snapshot;
	auto* Top = WidgetTree->ConstructWidget<UHorizontalBox>();
	Body->AddChildToVerticalBox(Top)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	auto* Picture = WidgetTree->ConstructWidget<UBorder>();
	Picture->SetBrushColor(UPDUITheme::Resolve(this)->Surface);
	Picture->SetPadding(FMargin(24));
	auto* PictureSlot = Top->AddChildToHorizontalBox(Picture);
	FSlateChildSize PictureSize(ESlateSizeRule::Fill); PictureSize.Value = .85f;
	PictureSlot->SetSize(PictureSize);
	PictureSlot->SetPadding(FMargin(0, 0, 32, 24));
	if (auto* Texture = State.Definition.Image.LoadSynchronous())
	{
		auto* Scale = WidgetTree->ConstructWidget<UScaleBox>();
		Scale->SetStretch(EStretch::ScaleToFit);
		Picture->AddChild(Scale);
		auto* Image = WidgetTree->ConstructWidget<UImage>();
		Image->SetBrushFromTexture(Texture, true);
		Scale->AddChild(Image);
	}
	else
	{
		auto* Placeholder = WidgetTree->ConstructWidget<UVerticalBox>();
		Picture->AddChild(Placeholder);
		AddText(Placeholder, State.Definition.RequiredItemName, false, true);
		AddText(Placeholder, QuestText(TEXT("Image.Placeholder")), true);
	}
	auto* Details = WidgetTree->ConstructWidget<UVerticalBox>();
	Top->AddChildToHorizontalBox(Details)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	AddText(Details, State.Definition.Title, false, true);
	AddText(Details, QuestText(State.bCompleted ? TEXT("State.Completed") : !State.bAccepted ? TEXT("State.Offered") :
		ViewModel->CanRequest() ? TEXT("State.Ready") : TEXT("State.Active")), true);
	AddText(Details, State.Definition.Description);
	const int64 Available = static_cast<int64>(State.InventoryMaterials) + State.WarehouseMaterials;
	AddText(Details, FText::Format(QuestText(TEXT("Goal.Format")), State.Definition.RequiredItemName,
		FText::AsNumber(State.bCompleted ? State.Definition.RequiredQuantity : FMath::Min<int64>(Available, State.Definition.RequiredQuantity)),
		FText::AsNumber(State.Definition.RequiredQuantity)));
	AddText(Details, FText::Format(QuestText(TEXT("Source.Format")), State.InventoryMaterials, State.WarehouseMaterials), true);
	AddText(Details, QuestText(TEXT("Source.Rule")), true);
	AddText(Details, QuestText(TEXT("Goal.Once")), true);
	auto* Bottom = WidgetTree->ConstructWidget<UHorizontalBox>();
	Body->AddChildToVerticalBox(Bottom)->SetPadding(FMargin(0, 16, 0, 0));
	auto* Rewards = WidgetTree->ConstructWidget<UVerticalBox>();
	Bottom->AddChildToHorizontalBox(Rewards)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	AddText(Rewards, QuestText(TEXT("Reward.Title")));
	AddText(Rewards, FText::Format(QuestText(TEXT("Reward.Format")), State.Definition.RewardItemName, State.Definition.RewardQuantity));
	AddText(Rewards, FText::Format(QuestText(TEXT("Reward.Warehouse")), State.WarehouseReward), true);
	if (!ButtonClass) ButtonClass = LoadClass<UPDButtonBase>(nullptr, TEXT("/Game/PADO/UI/Common/WBP_PDButton.WBP_PDButton_C"));
	if (ButtonClass)
	{
		auto* Action = CreateWidget<UPDButtonBase>(this, ButtonClass);
		Action->SetButtonText(QuestText(State.bCompleted ? TEXT("Button.Completed") : ViewModel->bBusy ? TEXT("Status.Processing") :
			!State.bAccepted ? TEXT("Button.Accept") : ViewModel->CanRequest() ? TEXT("Button.Submit") : TEXT("Button.Insufficient")));
		Action->SetIsEnabled(ViewModel->CanRequest());
		Action->OnClicked().AddWeakLambda(this, [this] { if (ViewModel) ViewModel->RequestAction(); });
		Bottom->AddChildToHorizontalBox(Action)->SetVerticalAlignment(VAlign_Bottom);
	}
	if (!ViewModel->StatusText.IsEmpty()) AddText(Body, ViewModel->StatusText, true);
}
