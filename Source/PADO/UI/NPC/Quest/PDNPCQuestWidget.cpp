#include "UI/NPC/Quest/PDNPCQuestWidget.h"
#include "UI/NPC/Quest/PDQuestViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UObject/ConstructorHelpers.h"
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

UPDNPCQuestWidget::UPDNPCQuestWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bApplyUITheme = false;
	static ConstructorHelpers::FClassFinder<UUserWidget> Layout(TEXT("/Game/PADO/UI/NPC/WBP_NPCLegacyQuestView"));
	if (Layout.Succeeded()) LayoutClass = Layout.Class;
}

TSharedRef<SWidget> UPDNPCQuestWidget::RebuildWidget()
{
	PDNPCDesigner::InstallLayout(this,LayoutClass);
	Body = Cast<UVerticalBox>(PDNPCDesigner::GetLayout(this)->GetRootWidget());
	if (auto* Button = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, TEXT("LegacyAction"))); Button && BoundAction.Get() != Button)
	{
		Button->OnClicked().AddWeakLambda(this,[this] { if (ViewModel) ViewModel->RequestAction(); });
		BoundAction = Button;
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

void UPDNPCQuestWidget::RefreshPresentation()
{
	if (!Body) return;
	const auto Label = [this](const TCHAR* Name,const FText& Value) {
		if (auto* Text = Cast<UCommonTextBlock>(PDNPCDesigner::FindWidget(this, Name))) { Text->SetText(Value); Text->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible); }
	};
	Label(TEXT("LegacyTest"),bTestMode ? QuestText(TEXT("Test.Mode")) : FText::GetEmpty());
	const bool bKnown = ViewModel && ViewModel->bKnown;
	for (const TCHAR* Name : {TEXT("LegacyTop"),TEXT("LegacyBottom")})
		if (UWidget* Part = PDNPCDesigner::FindWidget(this, Name)) Part->SetVisibility(bKnown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	Label(TEXT("LegacyStatus"),!bKnown ? ViewModel && !ViewModel->StatusText.IsEmpty() ? ViewModel->StatusText : QuestText(TEXT("Status.Pending")) : ViewModel->StatusText);
	if (!bKnown) return;
	const auto& State = ViewModel->Snapshot;
	auto* Image = Cast<UImage>(PDNPCDesigner::FindWidget(this, TEXT("LegacyImage")));
	UTexture2D* Texture = State.Definition.Image.LoadSynchronous();
	if (Image) { Image->SetBrushFromTexture(Texture); Image->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	Label(TEXT("LegacyPlaceholder"),Texture ? FText::GetEmpty() : QuestText(TEXT("Image.Placeholder")));
	Label(TEXT("LegacyQuestTitle"),State.Definition.Title);
	Label(TEXT("LegacyState"),QuestText(State.bCompleted ? TEXT("State.Completed") : !State.bAccepted ? TEXT("State.Offered") : ViewModel->CanRequest() ? TEXT("State.Ready") : TEXT("State.Active")));
	Label(TEXT("LegacyDescription"),State.Definition.Description);
	const int64 Available = static_cast<int64>(State.InventoryMaterials) + State.WarehouseMaterials;
	Label(TEXT("LegacyGoal"),FText::Format(QuestText(TEXT("Goal.Format")),State.Definition.RequiredItemName,FText::AsNumber(State.bCompleted ? State.Definition.RequiredQuantity : FMath::Min<int64>(Available,State.Definition.RequiredQuantity)),FText::AsNumber(State.Definition.RequiredQuantity)));
	Label(TEXT("LegacySource"),FText::Format(QuestText(TEXT("Source.Format")),State.InventoryMaterials,State.WarehouseMaterials));
	Label(TEXT("LegacyRule"),QuestText(TEXT("Source.Rule")));
	Label(TEXT("LegacyOnce"),QuestText(TEXT("Goal.Once")));
	Label(TEXT("LegacyRewardTitle"),QuestText(TEXT("Reward.Title")));
	Label(TEXT("LegacyReward"),FText::Format(QuestText(TEXT("Reward.Format")),State.Definition.RewardItemName,State.Definition.RewardQuantity));
	Label(TEXT("LegacyWarehouse"),FText::Format(QuestText(TEXT("Reward.Warehouse")),State.WarehouseReward));
	if (auto* Action = Cast<UPDButtonBase>(PDNPCDesigner::FindWidget(this, TEXT("LegacyAction"))))
	{
		Action->SetButtonText(QuestText(State.bCompleted ? TEXT("Button.Completed") : ViewModel->bBusy ? TEXT("Status.Processing") : !State.bAccepted ? TEXT("Button.Accept") : ViewModel->CanRequest() ? TEXT("Button.Submit") : TEXT("Button.Insufficient")));
		Action->SetIsEnabled(ViewModel->CanRequest());
	}
}
