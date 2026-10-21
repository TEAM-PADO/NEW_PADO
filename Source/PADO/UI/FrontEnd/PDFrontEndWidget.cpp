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
		if (!bUseMenuBackground) Background->SetColorAndOpacity(Theme->Dim);
		else if (auto* Texture = Theme->MenuBackground.LoadSynchronous()) Background->SetBrushFromTexture(Texture);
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
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bJoinCleanupFailed, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bProfileSelected, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bAwaitingProfile, Delegate);
		ViewModel->AddFieldValueChangedDelegate(UPDFrontEndViewModel::FFieldNotificationClassDescriptor::bPendingJoinReady, Delegate);
	}
	Page = RootPage;
	if (ViewModel && ViewModel->bAwaitingPassword) Page = TEXT("Password");
	if (ViewModel && ViewModel->bAwaitingProfile) { ShowStartGame(); return; }
	Render();
}

void UPDFrontEndWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	Super::NativeTick(Geometry, DeltaTime);
	if (ViewModel) ViewModel->RefreshCapabilities();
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
	if (SessionSearch) DraftSessionSearch = SessionSearch->GetText().ToString();
}

void UPDFrontEndWidget::HandleStateChanged(UObject*, UE::FieldNotification::FFieldId)
{
	if (ViewModel && ViewModel->bAwaitingProfile && Page != TEXT("Start")) { ShowStartGame(); return; }
	if (ViewModel && ViewModel->bAwaitingPassword) Page = TEXT("Password");
	else if (ViewModel && ViewModel->bProfileSelected && !ViewModel->bBusy && Page == TEXT("Start")) Page = TEXT("Multi");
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
	RememberInputs(); RoomName=nullptr; Password=nullptr; FocusButton=nullptr;
	SessionSearch=nullptr; SessionResults=nullptr;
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
		AddButton(Main,FrontEndText(TEXT("Menu.Options")),[this]{OpenSettings();});
		AddButton(Main,FrontEndText(TEXT("Menu.Quit")),[this]{UKismetSystemLibrary::QuitGame(this,GetOwningPlayer(),EQuitPreference::Quit,false);});
	}
	else if (Page == TEXT("Start"))
	{
		RenderSlots();
	}
	else
	{
		RenderMultiplayer();
	}
	// 첫 페이지가 아니면 뒤로, 멀티플레이 창의 첫 페이지는 닫기를 둔다.
	if (Page!=RootPage) AddButton(StatusArea,FrontEndText(TEXT("Button.Back")),[this]{NativeOnHandleBackAction();});
	else if (RootPage!=TEXT("Main")) AddButton(StatusArea,FrontEndText(TEXT("Button.Close")),[this]{Close();});
	if (ViewModel) AddText(StatusArea,ViewModel->StatusText);
	OnPresentationChanged();
	if (IsActivated() && FocusButton) FocusButton->SetFocus();
}

void UPDFrontEndWidget::Query(EPDFrontEndOperation Operation)
{
	if (ViewModel) {FPDFrontEndRequest Request;Request.Operation=Operation;ViewModel->Request(Request);}
}
void UPDFrontEndWidget::RenderSlots()
{
	AddText(Content,FrontEndText(TEXT("Menu.Start")),true);
	auto* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(); Content->AddChildToVerticalBox(Columns);
	auto* SlotsColumn = WidgetTree->ConstructWidget<UVerticalBox>(); auto* Details = WidgetTree->ConstructWidget<UVerticalBox>();
	Columns->AddChildToHorizontalBox(SlotsColumn)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	auto* DetailsSlot = Columns->AddChildToHorizontalBox(Details); DetailsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); DetailsSlot->SetPadding(FMargin(32,0,0,0));
	AddText(SlotsColumn,FrontEndText(TEXT("Slots.Title")));
	const bool bKnown = ViewModel && ViewModel->bSlotsKnown;
	for (int32 Index=0;Index<UPDFrontEndViewModel::MaxSlots;++Index)
	{
		const auto* Entry = ViewModel ? ViewModel->Slots.FindByPredicate([Index](const auto& Slot){return Slot.SlotIndex==Index;}) : nullptr;
		const bool bOccupied = Entry && Entry->bOccupied;
		const auto Label = FText::Format(FrontEndText(TEXT("Slots.Format")),Index+1,bKnown ? (bOccupied ? Entry->DisplayName : FrontEndText(TEXT("Slots.Empty"))) : FrontEndText(TEXT("Slots.Unknown")));
		auto* Button = AddButton(SlotsColumn,Label,[this,Index]{SelectedSlot=Index;Render();},bKnown);
		if (Button) {Button->SetIsSelectable(true);Button->SetIsSelected(SelectedSlot==Index,false);}
	}
	if (!bKnown) return;
	const auto* Selected = ViewModel->Slots.FindByPredicate([this](const auto& Slot){return Slot.SlotIndex==SelectedSlot;});
	if (Selected && Selected->bOccupied)
	{
		AddText(Details,FText::Format(FrontEndText(TEXT("Slots.Format")),SelectedSlot+1,Selected->DisplayName),true);
		// 읽을 수 없는 이유나 끝나지 않은 출격 경고를 먼저 보인다.
		if (!Selected->Description.IsEmpty()) AddText(Details,Selected->Description);
		if (Selected->bReadable)
		{
			const FText Time = Selected->LastSavedAtUtc > FDateTime::MinValue()
				? FText::AsDateTime(Selected->LastSavedAtUtc, EDateTimeStyle::Medium, EDateTimeStyle::Short)
				: FrontEndText(TEXT("Slots.NeverSaved"));
			AddText(Details, FText::Format(FrontEndText(TEXT("Slots.LastSaved")), Time));
		}
		// 시작이 왼쪽 위, 삭제는 아래에 둔다. 읽을 수 없는 데이터는 덮어쓰지 않고 삭제만 할 수 있다.
		AddButton(Details,FrontEndText(TEXT("Slots.Start")),[this]{Submit(EPDFrontEndOperation::LoadSlot);},Selected->bReadable);
		AddButton(Details,FrontEndText(TEXT("Slots.Delete")),[this]{ConfirmDelete();});
	}
	else
	{
		AddText(Details,FText::Format(FrontEndText(TEXT("Slots.Format")),SelectedSlot+1,FrontEndText(TEXT("Slots.Empty"))),true);
		AddButton(Details,FrontEndText(TEXT("Slots.Create")),[this]{Submit(EPDFrontEndOperation::CreateSlot);});
	}
}

void UPDFrontEndWidget::RenderMultiplayer()
{
	if (ViewModel && ViewModel->bJoinCleanupFailed && (Page == TEXT("Join") || Page == TEXT("Password")))
	{
		// 참가 실패 정리가 끝나야 새 참가를 받을 수 있어 다시 정리 또는 취소만 보여 준다.
		AddText(Content,FrontEndText(TEXT("Join.CleanupTitle")),true);
		AddText(Content,FrontEndText(TEXT("Join.CleanupHint")));
		AddButton(Content,FrontEndText(TEXT("Join.RetryCleanup")),[this]{if(ViewModel)ViewModel->RetryJoinCleanup();});
		AddButton(Content,FrontEndText(TEXT("Join.Cancel")),[this]{if(ViewModel)ViewModel->CancelPendingJoin();});
	}
	else if (Page == TEXT("Multi") || Page == RootPage)
	{
		AddText(Content,FrontEndText(TEXT("Multi.Title")),true);
		AddText(Content,FrontEndText(TEXT("Multi.Description")));
		if (ViewModel && ViewModel->bPendingJoinReady)
		{
			AddButton(Content,FrontEndText(TEXT("Join.Continue")),[this]{ViewModel->ContinueSelectedJoin();});
			AddButton(Content,FrontEndText(TEXT("Join.Cancel")),[this]{ViewModel->CancelPendingJoin();Render();});
		}
		else
		{
			AddButton(Content,FrontEndText(TEXT("Room.Create")),[this]{Page=TEXT("Create");Render();},ViewModel && ViewModel->bCanCreateSession);
			AddButton(Content,FrontEndText(TEXT("Multi.Join")),[this]{ShowJoinGame();},ViewModel && ViewModel->bCanCreateSession);
		}
	}
	else if (Page == TEXT("Create"))
	{
		AddText(Content,FrontEndText(TEXT("Room.Create")),true);
		RoomName=AddInput(Content,TEXT("Room.Name"));RoomName->SetText(FText::AsCultureInvariant(DraftRoomName));
		AddText(Content,FrontEndText(TEXT("Room.Access")));
		if (auto* Public = AddButton(Content,FrontEndText(TEXT("Room.Public")),[this]{bFriendsOnly=false;DraftPassword.Reset();Render();}))
		{ Public->SetIsSelectable(true); Public->SetIsSelected(!bFriendsOnly,false); }
		if (auto* Friends = AddButton(Content,FrontEndText(TEXT("Room.Friends")),[this]{bFriendsOnly=true;Render();},ViewModel && ViewModel->bSupportsFriendsPassword))
		{ Friends->SetIsSelectable(true); Friends->SetIsSelected(bFriendsOnly,false); }
		if (bFriendsOnly)
		{
			Password=AddInput(Content,TEXT("Room.Password"),true);Password->SetText(FText::AsCultureInvariant(DraftPassword));
			AddText(Content,FrontEndText(TEXT("Room.PasswordHint")));
		}
		AddButton(Content,FrontEndText(TEXT("Room.Create")),[this]{Submit(EPDFrontEndOperation::StartGame);},ViewModel && ViewModel->bCanCreateSession);
	}
	else if (Page == TEXT("Join"))
	{
		AddText(Content,FrontEndText(TEXT("Multi.Join")),true);
		SessionSearch=AddInput(Content,TEXT("Session.SearchLabel"));
		SessionSearch->SetIsReadOnly(false);
		SessionSearch->SetText(FText::AsCultureInvariant(DraftSessionSearch));
		SessionSearch->OnTextChanged.AddDynamic(this,&ThisClass::HandleSessionSearchChanged);
		SessionSearch->OnTextCommitted.AddDynamic(this,&ThisClass::HandleSessionSearchCommitted);
		AddButton(Content,FrontEndText(TEXT("Session.Search")),[this]{if(SessionSearch)HandleSessionSearchChanged(SessionSearch->GetText());});
		AddButton(Content,FrontEndText(TEXT("Button.Refresh")),[this]{Query(EPDFrontEndOperation::QuerySessions);});
		SessionResults=WidgetTree->ConstructWidget<UVerticalBox>();
		Content->AddChildToVerticalBox(SessionResults);
		RenderSessionResults();
	}
	else if (Page == TEXT("Password"))
	{
		AddText(Content,FrontEndText(TEXT("Room.Password")),true);
		Password=AddInput(Content,TEXT("Room.Password"),true);Password->SetText(FText::AsCultureInvariant(DraftPassword));
		AddText(Content,FrontEndText(TEXT("Room.PasswordHint")));
		AddButton(Content,FrontEndText(TEXT("Session.Join")),[this]{Submit(EPDFrontEndOperation::JoinSession);},!ViewModel || ViewModel->GetPasswordRetrySeconds()<=0);
	}
}

void UPDFrontEndWidget::HandleSessionSearchChanged(const FText& Text)
{
	DraftSessionSearch=Text.ToString();
	// 입력창을 다시 만들지 않아 한글 조합과 커서를 유지한다.
	RenderSessionResults();
}

void UPDFrontEndWidget::HandleSessionSearchCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod==ETextCommit::OnEnter) HandleSessionSearchChanged(Text);
}

void UPDFrontEndWidget::RenderSessionResults()
{
	if (!SessionResults) return;
	SessionResults->ClearChildren();
	if (!ViewModel || ViewModel->bBusy) return;
	const auto Rows=ViewModel->GetFilteredSessions(DraftSessionSearch);
	if (Rows.IsEmpty() && ViewModel->bSessionsKnown)
		AddText(SessionResults,FrontEndText(ViewModel->Sessions.IsEmpty()?TEXT("Session.Empty"):TEXT("Session.NoMatches")));
	for (const auto& Entry : Rows)
	{
		const auto Label=FText::Format(FrontEndText(Entry.bRequiresPassword?TEXT("Session.ProtectedFormat"):TEXT("Session.Format")),Entry.DisplayName,Entry.Players,Entry.Capacity);
		AddButton(SessionResults,Label,[this,Id=Entry.SessionId]{SelectedSession=Id;Submit(EPDFrontEndOperation::JoinSession);},Entry.bCanJoin && Entry.Players<Entry.Capacity);
	}
}

void UPDFrontEndWidget::Close()
{
	if (Password) Password->SetText(FText::GetEmpty());
	DraftPassword.Reset();
	if (ViewModel) ViewModel->CancelPendingJoin();
	DeactivateWidget();
}

void UPDFrontEndWidget::ShowMainMenu() {if(Password)Password->SetText(FText::GetEmpty());DraftPassword.Reset();Page=RootPage;if(ViewModel)ViewModel->CancelPendingJoin();Render();}
void UPDFrontEndWidget::ShowStartGame() {Page=TEXT("Start");if(ViewModel)ViewModel->BeginProfileSelection();Render();Query(EPDFrontEndOperation::QuerySlots);}
void UPDFrontEndWidget::ShowJoinGame() {Page=TEXT("Join");Render();Query(EPDFrontEndOperation::QuerySessions);}
bool UPDFrontEndWidget::NativeOnHandleBackAction()
{
	if (ViewModel && ViewModel->bBusy) return true;
	if(Page==TEXT("Password")) {if(Password)Password->SetText(FText::GetEmpty());DraftPassword.Reset();Page=TEXT("Join");if(ViewModel)ViewModel->CancelPendingJoin();Render();}
	else if (Page==TEXT("Create") || Page==TEXT("Join")) {Page=TEXT("Multi");Render();}
	else if (Page==RootPage && RootPage!=TEXT("Main")) Close();
	else ShowMainMenu();
	return true;
}
UWidget* UPDFrontEndWidget::NativeGetDesiredFocusTarget() const {return FocusButton;}

void UPDFrontEndWidget::Submit(EPDFrontEndOperation Operation)
{
	if (!ViewModel) return;
	RememberInputs();
	if (Page==TEXT("Password") && DraftPassword.IsEmpty()) {ViewModel->SetStatus(FrontEndText(TEXT("Status.InputRequired")));return;}
	FPDFrontEndRequest Request;Request.Operation=Operation;Request.SlotIndex=ViewModel->bSlotsKnown?SelectedSlot:INDEX_NONE;
	Request.RoomName=DraftRoomName;Request.bFriendsOnly=bFriendsOnly && Operation==EPDFrontEndOperation::StartGame;
	// 공개방 만들기와 목록에서 처음 참가할 때는 비밀번호를 보내지 않는다.
	Request.Password=(Request.bFriendsOnly || Page==TEXT("Password"))?DraftPassword:FString();Request.Destination=SelectedSession;
	if (ViewModel->Request(Request)) {if(Password)Password->SetText(FText::GetEmpty());DraftPassword.Reset();}
}

void UPDFrontEndWidget::ConfirmDelete()
{
	ShowDeleteDialog(SelectedSlot,false);
}

void UPDFrontEndWidget::ShowDeleteDialog(const int32 DeleteIndex, const bool bFinalWarning)
{
	const auto Class=LoadClass<UPDConfirmDialogWidget>(nullptr,TEXT("/Game/PADO/UI/Common/WBP_ConfirmDialog.WBP_ConfirmDialog_C"));
	if (!Class || !GetOwningLocalPlayer()) return;
	auto* UI=GetOwningLocalPlayer()->GetSubsystem<UPDUISubsystem>();
	auto* Dialog=Cast<UPDConfirmDialogWidget>(UI->PushWidgetToLayer(EPDUILayer::Modal,Class));
	if (!Dialog) return;
	// 되돌릴 수 없으므로 두 번 묻는다. 두 번째 창은 모든 데이터가 사라진다고 경고한다. 기본 초점·Esc는 취소다.
	FPDConfirmDialogArgs Args;
	Args.Title=FrontEndText(bFinalWarning?TEXT("Slots.DeleteFinalTitle"):TEXT("Slots.Delete"));
	Args.Body=FText::Format(FrontEndText(bFinalWarning?TEXT("Slots.DeleteFinalBody"):TEXT("Slots.DeleteConfirm")),DeleteIndex+1);
	Args.ConfirmText=FrontEndText(bFinalWarning?TEXT("Slots.DeleteFinalConfirm"):TEXT("Slots.Delete"));
	Args.CancelText=FrontEndText(TEXT("Button.Cancel"));
	Args.OnClosed=[Weak=TWeakObjectPtr<UPDFrontEndWidget>(this),DeleteIndex,bFinalWarning](EPDConfirmDialogResult Result)
	{
		auto* Self=Weak.Get();
		if (!Self || Result!=EPDConfirmDialogResult::Confirmed || !Self->ViewModel) return;
		if (!bFinalWarning) {Self->ShowDeleteDialog(DeleteIndex,true);return;}
		FPDFrontEndRequest Request;Request.Operation=EPDFrontEndOperation::DeleteSlot;Request.SlotIndex=DeleteIndex;Self->ViewModel->Request(Request);
	};
	Dialog->Setup(MoveTemp(Args));
}

void UPDFrontEndWidget::OpenSettings()
{
	if (!SettingsClass) SettingsClass=LoadClass<UCommonActivatableWidget>(nullptr,TEXT("/Game/PADO/UI/Settings/WBP_Settings.WBP_Settings_C"));
	if(auto* Player=GetOwningLocalPlayer()) if(auto* UI=Player->GetSubsystem<UPDUISubsystem>()) UI->PushWidgetToLayer(EPDUILayer::Menu,SettingsClass);
}
