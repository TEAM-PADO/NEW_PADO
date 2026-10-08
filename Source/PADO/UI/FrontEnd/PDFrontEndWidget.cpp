#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDConfirmDialogWidget.h"
#include "UI/Common/PDUITheme.h"
#include "UI/PDUISubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/EditableTextBox.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/Common/Struct/PDConfirmDialogArgs.h"

namespace { FText FrontEndText(const TCHAR* Key) { return UPDFrontEndViewModel::Text(Key); } }

UPDFrontEndWidget::UPDFrontEndWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bIsBackHandler = true;
	ViewModelClass = UPDFrontEndViewModel::StaticClass();
}

TSharedRef<SWidget> UPDFrontEndWidget::RebuildWidget()
{
	if (!WidgetTree->RootWidget)
	{
		const auto* Theme = UPDUITheme::Resolve(this);
		auto* Root = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Root;
		auto* Background = WidgetTree->ConstructWidget<UImage>();
		if (auto* Texture = Theme->MenuBackground.LoadSynchronous()) Background->SetBrushFromTexture(Texture);
		else Background->SetColorAndOpacity(Theme->Surface);
		auto* BackgroundSlot = Root->AddChildToOverlay(Background);
		BackgroundSlot->SetHorizontalAlignment(HAlign_Fill); BackgroundSlot->SetVerticalAlignment(VAlign_Fill);
		auto* Scale = WidgetTree->ConstructWidget<UScaleBox>();
		Scale->SetStretch(EStretch::ScaleToFit);
		auto* ScaleSlot = Root->AddChildToOverlay(Scale);
		ScaleSlot->SetHorizontalAlignment(HAlign_Fill); ScaleSlot->SetVerticalAlignment(VAlign_Fill);
		auto* Size = WidgetTree->ConstructWidget<USizeBox>();
		WindowSize = Size;
		Size->SetWidthOverride(Theme->MenuSize.X); Size->SetHeightOverride(Theme->MenuSize.Y); Scale->AddChild(Size);
		auto* Border = WidgetTree->ConstructWidget<UBorder>();
		WindowBorder = Border;
		Border->SetBrushColor(Theme->Panel); Border->SetPadding(Theme->PanelPadding); Size->AddChild(Border);
		auto* Body = WidgetTree->ConstructWidget<UVerticalBox>(); Border->AddChild(Body);
		auto* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
		Body->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Content = WidgetTree->ConstructWidget<UVerticalBox>();
		Scroll->AddChild(Content);
		StatusArea = WidgetTree->ConstructWidget<UVerticalBox>(); Body->AddChildToVerticalBox(StatusArea);
	}
	return Super::RebuildWidget();
}

void UPDFrontEndWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Player = GetOwningLocalPlayer())
		if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) ViewModel = Cast<UPDFrontEndViewModel>(UI->FindOrCreateViewModel(ViewModelClass));
	if (ViewModel)
	{
		const auto Delegate = INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleStateChanged);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bBusy, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bSlotsKnown, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::StatusText, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::Slots, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::Sessions, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bCanCreateSession, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bAwaitingPassword, Delegate);
	}
	Render();
}

void UPDFrontEndWidget::NativeDestruct()
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	if (ViewModel) ViewModel->CancelPendingJoin();
	DraftPassword.Reset();
	Super::NativeDestruct();
}

void UPDFrontEndWidget::RememberInputs()
{
	if (RoomName) DraftRoomName = RoomName->GetText().ToString();
	if (Password) DraftPassword = Password->GetText().ToString();
	if (Address) DraftAddress = Address->GetText().ToString();
}

void UPDFrontEndWidget::HandleStateChanged(UObject*, UE::FieldNotification::FFieldId)
{
	if (ViewModel && ViewModel->bAwaitingPassword && Page == TEXT("Join")) Page = TEXT("Password");
	Render();
}

UCommonTextBlock* UPDFrontEndWidget::AddText(UVerticalBox* Parent, FText Label, bool bTitle)
{
	auto* Text = WidgetTree->ConstructWidget<UCommonTextBlock>();
	Text->SetText(Label); Text->SetAutoWrapText(true);
	auto Font = Text->GetFont(); Font.Size = bTitle ? UPDUITheme::Resolve(this)->TitleFontSize : UPDUITheme::Resolve(this)->BodyFontSize;
	Text->SetFont(Font); Text->SetColorAndOpacity(UPDUITheme::Resolve(this)->Foreground);
	Parent->AddChildToVerticalBox(Text)->SetPadding(FMargin(0,0,0,16));
	return Text;
}

UPDButtonBase* UPDFrontEndWidget::AddButton(UVerticalBox* Parent, FText Label, TFunction<void()> Action, bool bEnabled)
{
	if (!ButtonClass) ButtonClass = LoadClass<UPDButtonBase>(nullptr,TEXT("/Game/PADO/UI/Common/WBP_PDButton.WBP_PDButton_C"));
	if (!ButtonClass) return nullptr;
	auto* Button = CreateWidget<UPDButtonBase>(this,ButtonClass);
	Button->SetButtonText(Label);
	Button->SetIsEnabled(bEnabled && (!ViewModel || !ViewModel->bBusy));
	Button->OnClicked().AddWeakLambda(this,[Action=MoveTemp(Action)]() { Action(); });
	Parent->AddChildToVerticalBox(Button)->SetPadding(FMargin(0,0,0,10));
	if (!FocusButton && Button->GetIsEnabled()) FocusButton = Button;
	return Button;
}

UEditableTextBox* UPDFrontEndWidget::AddInput(UVerticalBox* Parent, const TCHAR* LabelKey, bool bPassword)
{
	AddText(Parent,FrontEndText(LabelKey));
	auto* Input = WidgetTree->ConstructWidget<UEditableTextBox>();
	Input->SetIsPassword(bPassword);
	Input->SetIsReadOnly(ViewModel && ViewModel->bBusy);
	auto Style = Input->GetWidgetStyle();
	Style.BackgroundImageNormal.TintColor = UPDUITheme::Resolve(this)->Surface;
	Style.BackgroundImageHovered.TintColor = UPDUITheme::Resolve(this)->Surface;
	Style.BackgroundImageFocused.TintColor = UPDUITheme::Resolve(this)->Surface;
	Style.ForegroundColor = UPDUITheme::Resolve(this)->Foreground;
	Input->SetWidgetStyle(Style);
	Parent->AddChildToVerticalBox(Input)->SetPadding(FMargin(0,0,0,16));
	return Input;
}

void UPDFrontEndWidget::Render()
{
	if (!Content || !StatusArea) return;
	RememberInputs(); RoomName=nullptr; Password=nullptr; Address=nullptr; FocusButton=nullptr;
	Content->ClearChildren(); StatusArea->ClearChildren();
	if (WindowBorder) WindowBorder->SetBrushColor(Page==TEXT("Main")?FLinearColor::Transparent:UPDUITheme::Resolve(this)->Panel);
	if (WindowSize)
	{
		WindowSize->SetWidthOverride(Page==TEXT("Main")?UPDUITheme::Resolve(this)->MainMenuSize.X:UPDUITheme::Resolve(this)->MenuSize.X);
		WindowSize->SetHeightOverride(Page==TEXT("Main")?UPDUITheme::Resolve(this)->MainMenuSize.Y:UPDUITheme::Resolve(this)->MenuSize.Y);
	}
	if (Page == TEXT("Main"))
	{
		auto* MainSize=WidgetTree->ConstructWidget<USizeBox>();MainSize->SetWidthOverride(UPDUITheme::Resolve(this)->MainMenuButtonWidth);
		auto* MainSlot=Content->AddChildToVerticalBox(MainSize);MainSlot->SetHorizontalAlignment(HAlign_Left);MainSlot->SetPadding(FMargin(UPDUITheme::Resolve(this)->MainMenuOffset.X,UPDUITheme::Resolve(this)->MainMenuOffset.Y,0,0));
		auto* Main=WidgetTree->ConstructWidget<UVerticalBox>();MainSize->AddChild(Main);
		AddText(Main,FrontEndText(TEXT("Title.Brand")),true);
		AddButton(Main,FrontEndText(TEXT("Menu.Start")),[this]{ShowStartGame();});
		AddButton(Main,FrontEndText(TEXT("Menu.Join")),[this]{ShowJoinGame();});
		AddButton(Main,FrontEndText(TEXT("Menu.Options")),[this]{OpenSettings();});
		AddButton(Main,FrontEndText(TEXT("Menu.Quit")),[this]{UKismetSystemLibrary::QuitGame(this,GetOwningPlayer(),EQuitPreference::Quit,false);});
	}
	else if (Page == TEXT("Start"))
	{
		AddText(Content,FrontEndText(TEXT("Menu.Start")),true);
		auto* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(); Content->AddChildToVerticalBox(Columns);
		auto* SlotsColumn = WidgetTree->ConstructWidget<UVerticalBox>(); auto* Details = WidgetTree->ConstructWidget<UVerticalBox>();
		Columns->AddChildToHorizontalBox(SlotsColumn)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		auto* DetailsSlot = Columns->AddChildToHorizontalBox(Details); DetailsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); DetailsSlot->SetPadding(FMargin(32,0,0,0));
		AddText(SlotsColumn,FrontEndText(TEXT("Slots.Title")));
		if (ViewModel && !ViewModel->bSlotsKnown) AddText(SlotsColumn,FrontEndText(TEXT("Status.SavePending")));
		for (int32 Index=0;Index<3;++Index)
		{
			const auto* Entry = ViewModel ? ViewModel->Slots.FindByPredicate([Index](const auto& Slot){return Slot.SlotIndex==Index;}) : nullptr;
			const auto Label = FText::Format(FrontEndText(TEXT("Slots.Format")),Index+1,ViewModel && ViewModel->bSlotsKnown ? (Entry && Entry->bOccupied ? Entry->DisplayName : FrontEndText(TEXT("Slots.Empty"))) : FrontEndText(TEXT("Slots.Unknown")));
			auto* Button = AddButton(SlotsColumn,Label,[this,Index]{SelectedSlot=Index;Render();},ViewModel && ViewModel->bSlotsKnown);
			if (Button) {Button->SetIsSelectable(true);Button->SetIsSelected(SelectedSlot==Index,false);}
		}
		const auto* Selected = ViewModel ? ViewModel->Slots.FindByPredicate([this](const auto& Slot){return Slot.SlotIndex==SelectedSlot;}) : nullptr;
		AddText(Details,Selected && Selected->bOccupied ? Selected->DisplayName : FrontEndText(TEXT("Room.Create")),true);
		if (Selected && Selected->bOccupied)
		{
			AddText(Details,Selected->Description);
			AddButton(Details,FrontEndText(TEXT("Slots.Delete")),[this]{ConfirmDelete();});
		}
		RoomName=AddInput(Details,TEXT("Room.Name"));RoomName->SetText(FText::AsCultureInvariant(DraftRoomName));
		AddText(Details,FrontEndText(TEXT("Room.Access")));
		if (auto* Public = AddButton(Details,FrontEndText(TEXT("Room.Public")),[this]{bFriendsOnly=false;DraftPassword.Reset();Render();}))
		{ Public->SetIsSelectable(true); Public->SetIsSelected(!bFriendsOnly,false); }
		if (auto* Friends = AddButton(Details,FrontEndText(TEXT("Room.Friends")),[this]{bFriendsOnly=true;Render();},ViewModel && ViewModel->bSupportsFriendsPassword))
		{ Friends->SetIsSelectable(true); Friends->SetIsSelected(bFriendsOnly,false); }
		if (bFriendsOnly) {Password=AddInput(Details,TEXT("Room.Password"),true);Password->SetText(FText::AsCultureInvariant(DraftPassword));}
		AddButton(Content,Selected && Selected->bOccupied ? FrontEndText(TEXT("Slots.Start")) : FrontEndText(TEXT("Room.Create")),[this]{Submit(EPDFrontEndOperation::StartGame);},ViewModel && (ViewModel->bSlotsKnown || ViewModel->bCanCreateSession));
		AddButton(Content,FrontEndText(TEXT("Button.Refresh")),[this]{Query(EPDFrontEndOperation::QuerySlots);});
	}
	else if (Page == TEXT("Join"))
	{
		AddText(Content,FrontEndText(TEXT("Menu.Join")),true);
		AddButton(Content,FrontEndText(TEXT("Button.Refresh")),[this]{Query(EPDFrontEndOperation::QuerySessions);});
		if (!ViewModel || ViewModel->Sessions.IsEmpty()) AddText(Content,FrontEndText(TEXT("Session.Empty")));
		if (ViewModel) for (const auto& Entry : ViewModel->Sessions)
		{
			const auto Label=FText::Format(FrontEndText(Entry.bRequiresPassword?TEXT("Session.ProtectedFormat"):TEXT("Session.Format")),Entry.DisplayName,Entry.Players,Entry.Capacity);
			AddButton(Content,Label,[this,Entry]{SelectedSession=Entry.SessionId;Submit(EPDFrontEndOperation::JoinSession);},Entry.bCanJoin && Entry.Players<Entry.Capacity);
		}
		AddButton(Content,FrontEndText(TEXT("Session.Direct")),[this]{Page=TEXT("Direct");Render();});
	}
	else if (Page==TEXT("Password") || Page==TEXT("Direct"))
	{
		AddText(Content,FrontEndText(Page==TEXT("Password")?TEXT("Room.Password"):TEXT("Session.Direct")),true);
		if (Page==TEXT("Password")) {Password=AddInput(Content,TEXT("Room.Password"),true);Password->SetText(FText::AsCultureInvariant(DraftPassword));}
		else {AddText(Content,FrontEndText(TEXT("Status.DirectPending")));Address=AddInput(Content,TEXT("Session.Address"));Address->SetText(FText::AsCultureInvariant(DraftAddress));}
		AddButton(Content,FrontEndText(TEXT("Session.Join")),[this]{Submit(Page==TEXT("Password")?EPDFrontEndOperation::JoinSession:EPDFrontEndOperation::JoinAddress);});
	}
	if (Page!=TEXT("Main")) AddButton(StatusArea,FrontEndText(TEXT("Button.Back")),[this]{NativeOnHandleBackAction();});
	if (ViewModel) AddText(StatusArea,ViewModel->StatusText);
	OnPresentationChanged();
	if (IsActivated() && FocusButton) FocusButton->SetFocus();
}

void UPDFrontEndWidget::Query(EPDFrontEndOperation Operation)
{
	if (ViewModel) {FPDFrontEndRequest Request;Request.Operation=Operation;ViewModel->Request(Request);}
}
void UPDFrontEndWidget::ShowMainMenu() {if(Password)Password->SetText(FText::GetEmpty());DraftPassword.Reset();Page=TEXT("Main");if(ViewModel)ViewModel->CancelPendingJoin();Render();}
void UPDFrontEndWidget::ShowStartGame() {Page=TEXT("Start");Render();Query(EPDFrontEndOperation::QuerySlots);}
void UPDFrontEndWidget::ShowJoinGame() {Page=TEXT("Join");Render();Query(EPDFrontEndOperation::QuerySessions);}
bool UPDFrontEndWidget::NativeOnHandleBackAction()
{
	if (ViewModel && ViewModel->bBusy) return true;
	if(Page==TEXT("Password")||Page==TEXT("Direct")) {if(Password)Password->SetText(FText::GetEmpty());DraftPassword.Reset();Page=TEXT("Join");if(ViewModel)ViewModel->CancelPendingJoin();Render();}
	else ShowMainMenu();
	return true;
}
UWidget* UPDFrontEndWidget::NativeGetDesiredFocusTarget() const {return FocusButton;}

void UPDFrontEndWidget::Submit(EPDFrontEndOperation Operation)
{
	if (!ViewModel) return;
	RememberInputs();
	if ((Operation==EPDFrontEndOperation::JoinAddress && DraftAddress.TrimStartAndEnd().IsEmpty()) ||
		(Page==TEXT("Password") && DraftPassword.IsEmpty())) {ViewModel->SetStatus(FrontEndText(TEXT("Status.InputRequired")));return;}
	FPDFrontEndRequest Request;Request.Operation=Operation;Request.SlotIndex=ViewModel->bSlotsKnown?SelectedSlot:INDEX_NONE;
	Request.RoomName=DraftRoomName;Request.bFriendsOnly=bFriendsOnly && Operation==EPDFrontEndOperation::StartGame;
	Request.Password=DraftPassword;Request.Destination=Operation==EPDFrontEndOperation::JoinAddress?DraftAddress:SelectedSession;
	if (ViewModel->Request(Request)) {if(Password)Password->SetText(FText::GetEmpty());DraftPassword.Reset();}
}

void UPDFrontEndWidget::ConfirmDelete()
{
	const auto Class=LoadClass<UPDConfirmDialogWidget>(nullptr,TEXT("/Game/PADO/UI/Common/WBP_ConfirmDialog.WBP_ConfirmDialog_C"));
	if (!Class || !GetOwningLocalPlayer()) return;
	auto* UI=GetOwningLocalPlayer()->GetSubsystem<UPDUISubsystem>();
	auto* Dialog=Cast<UPDConfirmDialogWidget>(UI->PushWidgetToLayer(EPDUILayer::Modal,Class));
	if (!Dialog) return;
	const int32 DeleteIndex=SelectedSlot;
	FPDConfirmDialogArgs Args;Args.Title=FrontEndText(TEXT("Slots.Delete"));Args.Body=FText::Format(FrontEndText(TEXT("Slots.DeleteConfirm")),DeleteIndex+1);
	Args.ConfirmText=FrontEndText(TEXT("Slots.Delete"));Args.CancelText=FrontEndText(TEXT("Button.Cancel"));
	Args.OnClosed=[Weak=TWeakObjectPtr<UPDFrontEndWidget>(this),DeleteIndex](EPDConfirmDialogResult Result)
	{
		if(auto* Self=Weak.Get();Self && Result==EPDConfirmDialogResult::Confirmed && Self->ViewModel)
		{FPDFrontEndRequest Request;Request.Operation=EPDFrontEndOperation::DeleteSlot;Request.SlotIndex=DeleteIndex;Self->ViewModel->Request(Request);}
	};
	Dialog->Setup(MoveTemp(Args));
}

void UPDFrontEndWidget::OpenSettings()
{
	if (!SettingsClass) SettingsClass=LoadClass<UCommonActivatableWidget>(nullptr,TEXT("/Game/PADO/UI/Settings/WBP_Settings.WBP_Settings_C"));
	if(auto* Player=GetOwningLocalPlayer()) if(auto* UI=Player->GetSubsystem<UPDUISubsystem>()) UI->PushWidgetToLayer(EPDUILayer::Menu,SettingsClass);
}
