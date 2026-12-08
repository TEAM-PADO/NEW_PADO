#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "UI/FrontEnd/PDFrontEndGateScene.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/Common/PDConfirmDialogWidget.h"
#include "UI/PDUISubsystem.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/PanelWidget.h"
#include "Components/WidgetSwitcher.h"
#include "Components/EditableTextBox.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/Common/Struct/PDConfirmDialogArgs.h"
#include "UI/PDUILog.h"

namespace
{
	FText FrontEndText(const TCHAR* Key) { return UPDFrontEndViewModel::Text(Key); }
	const FName FrontEndPages[] = {TEXT("Main"), TEXT("Start"), TEXT("Multi"), TEXT("Create"), TEXT("Join"), TEXT("Password")};
	void Show(UWidget* Widget, bool bShow)
	{
		if (Widget) Widget->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	void SetInput(UEditableTextBox* Input, const FString& Value)
	{
		// Do not reset selection/caret or an in-progress IME composition for unchanged data.
		if (Input && Input->GetText().ToString() != Value) Input->SetText(FText::AsCultureInvariant(Value));
	}
	UPDButtonBase* FirstEnabledButton(UWidget* Widget)
	{
		if (!Widget || !Widget->IsVisible() || !Widget->GetIsEnabled()) return nullptr;
		if (auto* Button = Cast<UPDButtonBase>(Widget)) return Button;
		if (auto* Panel = Cast<UPanelWidget>(Widget))
			for (auto* Child : Panel->GetAllChildren())
				if (auto* Button = FirstEnabledButton(Child)) return Button;
		return nullptr;
	}
}

UPDFrontEndWidget::UPDFrontEndWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bIsBackHandler = true;
	ViewModelClass = UPDFrontEndViewModel::StaticClass();
}

TSharedRef<SWidget> UPDFrontEndWidget::RebuildWidget()
{
	PDUIAuthored::Install(*this, TEXT("/Game/PADO/UI/FrontEnd/WBP_FrontEnd.WBP_FrontEnd_C"));
	BindControls();
	return Super::RebuildWidget();
}

UPDButtonBase* UPDFrontEndWidget::FindButton(FName Name) const
{
	return Cast<UPDButtonBase>(GetWidgetFromName(Name));
}

void UPDFrontEndWidget::BindButton(FName Name, TFunction<void()> Action)
{
	if (auto* Button = FindButton(Name))
	{
		BoundButtons.Add(Button);
		Button->OnClicked().AddWeakLambda(this, [Action=MoveTemp(Action)] { Action(); });
	}
	else UE_LOG(LogPDUI, Error, TEXT("%s: missing authored frontend button %s"), *GetName(), *Name.ToString());
}

void UPDFrontEndWidget::BindControls()
{
	if (bControlsBound) return;
	// Generated WBP bindings and native compatibility hosts resolve identical named controls.
#define PD_FRONTEND_BIND(Name, Type) Name = Cast<Type>(GetWidgetFromName(TEXT(#Name)))
	PD_FRONTEND_BIND(Switcher_Pages, UWidgetSwitcher);
	PD_FRONTEND_BIND(Image_Background, UImage);
	PD_FRONTEND_BIND(Image_InGameDim, UImage);
	PD_FRONTEND_BIND(Panel_SlotDetails, UWidget);
	PD_FRONTEND_BIND(Panel_SlotOccupied, UWidget);
	PD_FRONTEND_BIND(Panel_SlotEmpty, UWidget);
	PD_FRONTEND_BIND(Text_SlotTitle, UCommonTextBlock);
	PD_FRONTEND_BIND(Text_SlotDescription, UCommonTextBlock);
	PD_FRONTEND_BIND(Text_SlotLastSaved, UCommonTextBlock);
	PD_FRONTEND_BIND(Panel_MultiActions, UWidget);
	PD_FRONTEND_BIND(Panel_PendingJoin, UWidget);
	PD_FRONTEND_BIND(Panel_CreatePassword, UWidget);
	PD_FRONTEND_BIND(Panel_JoinNormal, UWidget);
	PD_FRONTEND_BIND(Panel_JoinRecovery, UWidget);
	PD_FRONTEND_BIND(Text_SessionEmpty, UCommonTextBlock);
	PD_FRONTEND_BIND(SessionRowTemplate, UPDButtonBase);
	PD_FRONTEND_BIND(RoomName, UEditableTextBox);
	PD_FRONTEND_BIND(CreatePassword, UEditableTextBox);
	PD_FRONTEND_BIND(JoinPassword, UEditableTextBox);
	PD_FRONTEND_BIND(SessionSearch, UEditableTextBox);
	PD_FRONTEND_BIND(SessionResults, UVerticalBox);
#undef PD_FRONTEND_BIND
	if (!Switcher_Pages || !SessionRowTemplate || !RoomName || !CreatePassword || !JoinPassword || !SessionSearch || !SessionResults)
	{
		UE_LOG(LogPDUI, Error, TEXT("%s: WBP_FrontEnd authored view is incomplete"), *GetName());
		return;
	}
	bControlsBound = true;
	BindButton(TEXT("Button_MainStart"), [this] { ShowStartGame(); });
	// 튜토리얼 버튼은 메인 메뉴 WBP에만 있다. 같은 위젯을 쓰는 다른 화면에서는 없어도 된다.
	if (FindButton(TEXT("Button_MainTutorial"))) BindButton(TEXT("Button_MainTutorial"), [this] { ShowTutorialDialog(); });
	BindButton(TEXT("Button_MainOptions"), [this] { OpenSettings(); });
	BindButton(TEXT("Button_MainQuit"), [this] { UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false); });
	for (int32 Index=0; Index<UPDFrontEndViewModel::MaxSlots; ++Index)
	{
		const FName Name(*FString::Printf(TEXT("Button_Profile%d"), Index));
		BindButton(Name, [this,Index] { SelectedSlot=Index; Render(); });
		if (auto* Button=FindButton(Name)) Button->SetIsSelectable(true);
	}
	BindButton(TEXT("Button_SlotLoad"), [this] { Submit(EPDFrontEndOperation::LoadSlot); });
	BindButton(TEXT("Button_SlotDelete"), [this] { ConfirmDelete(); });
	BindButton(TEXT("Button_SlotCreate"), [this] { Submit(EPDFrontEndOperation::CreateSlot); });
	if (FindButton(TEXT("Button_SlotRefresh")))
		BindButton(TEXT("Button_SlotRefresh"), [this] { Query(EPDFrontEndOperation::QuerySlots); });
	BindButton(TEXT("Button_MultiCreate"), [this] { Page=TEXT("Create"); Render(); });
	BindButton(TEXT("Button_MultiJoin"), [this] { ShowJoinGame(); });
	BindButton(TEXT("Button_JoinContinue"), [this] { if (ViewModel) ViewModel->ContinueSelectedJoin(); });
	BindButton(TEXT("Button_JoinCancel"), [this] { if (ViewModel) ViewModel->CancelPendingJoin(); Render(); });
	BindButton(TEXT("Button_RoomPublic"), [this] { RememberInputs(); bFriendsOnly=false; ClearPasswords(); Render(); });
	BindButton(TEXT("Button_RoomFriends"), [this] { bFriendsOnly=true; Render(); });
	for (FName Name : {FName(TEXT("Button_RoomPublic")), FName(TEXT("Button_RoomFriends"))})
		if (auto* Button=FindButton(Name)) Button->SetIsSelectable(true);
	BindButton(TEXT("Button_RoomCreate"), [this] { Submit(EPDFrontEndOperation::StartGame); });
	BindButton(TEXT("Button_SessionSearch"), [this] { HandleSessionSearchChanged(SessionSearch->GetText()); });
	BindButton(TEXT("Button_SessionRefresh"), [this] { Query(EPDFrontEndOperation::QuerySessions); });
	BindButton(TEXT("Button_PasswordJoin"), [this] { Submit(EPDFrontEndOperation::JoinSession); });
	BindButton(TEXT("Button_JoinRetryCleanup"), [this] { if (ViewModel) ViewModel->RetryJoinCleanup(); });
	BindButton(TEXT("Button_JoinRecoveryCancel"), [this] { if (ViewModel) ViewModel->CancelPendingJoin(); });
	for (const FName Name : FrontEndPages)
		BindButton(FName(*(TEXT("Button_")+Name.ToString()+TEXT("Back"))), [this] { NativeOnHandleBackAction(); });
	SessionSearch->OnTextChanged.AddUniqueDynamic(this, &ThisClass::HandleSessionSearchChanged);
	SessionSearch->OnTextCommitted.AddUniqueDynamic(this, &ThisClass::HandleSessionSearchCommitted);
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

void UPDFrontEndWidget::ClearPasswords()
{
	if (CreatePassword) CreatePassword->SetText(FText::GetEmpty());
	if (JoinPassword) JoinPassword->SetText(FText::GetEmpty());
	DraftPassword.Reset();
}

void UPDFrontEndWidget::NativeDestruct()
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	if (ViewModel) ViewModel->CancelPendingJoin();
	ClearPasswords();
	Super::NativeDestruct();
}

void UPDFrontEndWidget::RememberInputs()
{
	if (RenderedPage==TEXT("Create") && RoomName) DraftRoomName=RoomName->GetText().ToString();
	if (Password) DraftPassword=Password->GetText().ToString();
	if (SessionSearch) DraftSessionSearch=SessionSearch->GetText().ToString();
}

void UPDFrontEndWidget::HandleStateChanged(UObject*, UE::FieldNotification::FFieldId)
{
	if (ViewModel && ViewModel->bAwaitingProfile && Page!=TEXT("Start")) { ShowStartGame(); return; }
	if (ViewModel && ViewModel->bAwaitingPassword) Page=TEXT("Password");
	else if (ViewModel && ViewModel->bProfileSelected && !ViewModel->bBusy && Page==TEXT("Start")) Page=TEXT("Multi");
	Render();
}

void UPDFrontEndWidget::SetButtonEnabled(FName Name, bool bEnabled)
{
	if (auto* Button=FindButton(Name)) Button->SetIsEnabled(bEnabled && (!ViewModel || !ViewModel->bBusy));
}

void UPDFrontEndWidget::Render()
{
	if (!bControlsBound) return;
	RememberInputs();
	const bool bBusy=ViewModel && ViewModel->bBusy;
	const bool bCleanup=ViewModel && ViewModel->bJoinCleanupFailed && (Page==TEXT("Join") || Page==TEXT("Password"));
	const FName VisiblePage=bCleanup ? FName(TEXT("Join")) : Page;
	int32 Index=0;
	for (int32 I=0; I<UE_ARRAY_COUNT(FrontEndPages); ++I) if (FrontEndPages[I]==VisiblePage) Index=I;
	Switcher_Pages->SetActiveWidgetIndex(Index);
	// 메인 메뉴 맵에 3D 장면이 있으면 배경 이미지 대신 그 장면을 보여 주고, 페이지에 맞춰 차원문을 가동한다.
	const bool bSceneBackground=bUseMenuBackground && APDFrontEndGateScene::NotifyMenuPage(this, VisiblePage);
	Show(Image_Background, bUseMenuBackground && !bSceneBackground);
	Show(Image_InGameDim, !bUseMenuBackground);
	for (const auto& Button : BoundButtons) Button->SetIsEnabled(!bBusy);
	Password=Page==TEXT("Create") && bFriendsOnly ? CreatePassword.Get() : Page==TEXT("Password") ? JoinPassword.Get() : nullptr;
	SetInput(RoomName,DraftRoomName);
	if (Password) SetInput(Password,DraftPassword);
	SetInput(SessionSearch,DraftSessionSearch);
	RoomName->SetIsReadOnly(bBusy);
	CreatePassword->SetIsReadOnly(bBusy);
	JoinPassword->SetIsReadOnly(bBusy);
	// Filtering cached results remains editable while a backend query is in flight.
	SessionSearch->SetIsReadOnly(false);
	RenderSlots();
	RenderMultiplayer();
	RenderPresentation();
	for (const FName Name : FrontEndPages)
	{
		if (auto* Back=FindButton(FName(*(TEXT("Button_")+Name.ToString()+TEXT("Back")))))
		{
			Show(Back, Page!=RootPage || RootPage!=TEXT("Main"));
			Back->SetButtonText(FrontEndText(Page==RootPage ? TEXT("Button.Close") : TEXT("Button.Back")));
		}
		if (auto* Status=Cast<UCommonTextBlock>(GetWidgetFromName(FName(*(TEXT("Text_")+Name.ToString()+TEXT("Status"))))))
			Status->SetText(ViewModel ? ViewModel->StatusText : FText::GetEmpty());
	}
	FocusButton=FirstEnabledButton(Switcher_Pages->GetActiveWidget());
	OnPresentationChanged();
	if (IsActivated() && FocusButton && (RenderedPage!=Page || bRenderedCleanup!=bCleanup)) FocusButton->SetFocus();
	RenderedPage=Page;
	bRenderedCleanup=bCleanup;
}

void UPDFrontEndWidget::Query(EPDFrontEndOperation Operation)
{
	if (ViewModel) { FPDFrontEndRequest Request; Request.Operation=Operation; ViewModel->Request(Request); }
}

void UPDFrontEndWidget::RenderSlots()
{
	const bool bKnown=ViewModel && ViewModel->bSlotsKnown;
	for (int32 Index=0; Index<UPDFrontEndViewModel::MaxSlots; ++Index)
	{
		const auto* Entry=ViewModel ? ViewModel->Slots.FindByPredicate([Index](const auto& Slot) { return Slot.SlotIndex==Index; }) : nullptr;
		const FName Name(*FString::Printf(TEXT("Button_Profile%d"),Index));
		if (auto* Button=FindButton(Name))
		{
			Button->SetButtonText(FText::Format(FrontEndText(TEXT("Slots.Format")),Index+1,bKnown ? (Entry && Entry->bOccupied ? Entry->DisplayName : FrontEndText(TEXT("Slots.Empty"))) : FrontEndText(TEXT("Slots.Unknown"))));
			SetButtonEnabled(Name,bKnown);
			Button->SetIsSelected(SelectedSlot==Index,false);
		}
	}
	Show(Panel_SlotDetails,bKnown);
	if (!bKnown) return;
	const auto* Selected=ViewModel->Slots.FindByPredicate([this](const auto& Slot) { return Slot.SlotIndex==SelectedSlot; });
	const bool bOccupied=Selected && Selected->bOccupied;
	Show(Panel_SlotOccupied,bOccupied);
	Show(Panel_SlotEmpty,!bOccupied);
	Text_SlotTitle->SetText(FText::Format(FrontEndText(TEXT("Slots.Format")),SelectedSlot+1,bOccupied ? Selected->DisplayName : FrontEndText(TEXT("Slots.Empty"))));
	Text_SlotDescription->SetText(bOccupied ? Selected->Description : FText::GetEmpty());
	Show(Text_SlotDescription,bOccupied && !Selected->Description.IsEmpty());
	Show(Text_SlotLastSaved,bOccupied && Selected->bReadable);
	if (bOccupied && Selected->bReadable)
	{
		const FText Time=Selected->LastSavedAtUtc>FDateTime::MinValue() ? FText::AsDateTime(Selected->LastSavedAtUtc,EDateTimeStyle::Medium,EDateTimeStyle::Short) : FrontEndText(TEXT("Slots.NeverSaved"));
		Text_SlotLastSaved->SetText(FText::Format(FrontEndText(TEXT("Slots.LastSaved")),Time));
	}
	SetButtonEnabled(TEXT("Button_SlotLoad"),bOccupied && Selected->bReadable);
}

void UPDFrontEndWidget::RenderMultiplayer()
{
	const bool bPending=ViewModel && ViewModel->bPendingJoinReady;
	const bool bCleanup=ViewModel && ViewModel->bJoinCleanupFailed;
	Show(Panel_MultiActions,!bPending);
	Show(Panel_PendingJoin,bPending);
	Show(Panel_CreatePassword,bFriendsOnly);
	Show(Panel_JoinNormal,!bCleanup);
	Show(Panel_JoinRecovery,bCleanup);
	SetButtonEnabled(TEXT("Button_MultiCreate"),ViewModel && ViewModel->bCanCreateSession);
	SetButtonEnabled(TEXT("Button_MultiJoin"),ViewModel && ViewModel->bCanCreateSession);
	SetButtonEnabled(TEXT("Button_RoomFriends"),ViewModel && ViewModel->bSupportsFriendsPassword);
	SetButtonEnabled(TEXT("Button_RoomCreate"),ViewModel && ViewModel->bCanCreateSession);
	SetButtonEnabled(TEXT("Button_PasswordJoin"),!ViewModel || ViewModel->GetPasswordRetrySeconds()<=0);
	if (auto* Public=FindButton(TEXT("Button_RoomPublic"))) Public->SetIsSelected(!bFriendsOnly,false);
	if (auto* Friends=FindButton(TEXT("Button_RoomFriends"))) Friends->SetIsSelected(bFriendsOnly,false);
	if (Page==TEXT("Join") && !bCleanup) RenderSessionResults();
}

void UPDFrontEndWidget::HandleSessionSearchChanged(const FText& Text)
{
	DraftSessionSearch=Text.ToString();
	RenderSessionResults();
	RenderPresentation();
}

void UPDFrontEndWidget::HandleSessionSearchCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod==ETextCommit::OnEnter) HandleSessionSearchChanged(Text);
}

void UPDFrontEndWidget::RenderSessionResults()
{
	if (!SessionResults || !SessionRowTemplate) return;
	SessionResults->ClearChildren();
	Show(Text_SessionEmpty,false);
	if (!ViewModel || ViewModel->bBusy) return;
	const auto Rows=ViewModel->GetFilteredSessions(DraftSessionSearch);
	if (Rows.IsEmpty() && ViewModel->bSessionsKnown)
	{
		Text_SessionEmpty->SetText(FrontEndText(ViewModel->Sessions.IsEmpty() ? TEXT("Session.Empty") : TEXT("Session.NoMatches")));
		Show(Text_SessionEmpty,true);
	}
	for (const auto& Entry : Rows)
	{
		auto* Button=PDUIAuthored::Clone(*this,SessionRowTemplate.Get());
		Button->SetVisibility(ESlateVisibility::Visible);
		// The authored row owns column widths/fonts. Older views keep the single-label format.
		if (auto* Count=Cast<UCommonTextBlock>(Button->GetWidgetFromName(TEXT("Text_Players"))))
		{
			Button->SetButtonText(Entry.DisplayName);
			Count->SetText(FText::Format(FrontEndText(TEXT("Session.PlayerCount")),Entry.Players,Entry.Capacity));
			if (auto* Access=Cast<UCommonTextBlock>(Button->GetWidgetFromName(TEXT("Text_Access"))))
				Access->SetText(FrontEndText(Entry.bRequiresPassword ? TEXT("Room.ProtectedShort") : TEXT("Room.PublicShort")));
			if (auto* Action=Cast<UCommonTextBlock>(Button->GetWidgetFromName(TEXT("Text_Action"))))
				Action->SetText(FrontEndText(Entry.Players>=Entry.Capacity ? TEXT("Session.FullShort") : !Entry.bCanJoin ? TEXT("Session.UnavailableShort") : TEXT("Session.Join")));
		}
		else Button->SetButtonText(FText::Format(FrontEndText(Entry.bRequiresPassword ? TEXT("Session.ProtectedFormat") : TEXT("Session.Format")),Entry.DisplayName,Entry.Players,Entry.Capacity));
		Button->SetToolTipText(FText::Format(FrontEndText(Entry.bRequiresPassword ? TEXT("Session.ProtectedFormat") : TEXT("Session.Format")),Entry.DisplayName,Entry.Players,Entry.Capacity));
		Button->SetIsEnabled(Entry.bCanJoin && Entry.Players<Entry.Capacity);
		Button->OnClicked().AddWeakLambda(this,[this,Id=Entry.SessionId] { SelectedSession=Id; Submit(EPDFrontEndOperation::JoinSession); });
		auto* RowSlot=SessionResults->AddChildToVerticalBox(Button);
		if (const auto* TemplateSlot=Cast<UVerticalBoxSlot>(SessionRowTemplate->Slot))
		{
			RowSlot->SetPadding(TemplateSlot->GetPadding());
			RowSlot->SetSize(TemplateSlot->GetSize());
			RowSlot->SetHorizontalAlignment(TemplateSlot->GetHorizontalAlignment());
			RowSlot->SetVerticalAlignment(TemplateSlot->GetVerticalAlignment());
		}
	}
}

void UPDFrontEndWidget::Close()
{
	ClearPasswords();
	if (ViewModel) ViewModel->CancelPendingJoin();
	DeactivateWidget();
}

void UPDFrontEndWidget::ShowMainMenu() {ClearPasswords();Page=RootPage;if(ViewModel)ViewModel->CancelPendingJoin();Render();}
void UPDFrontEndWidget::ShowStartGame() {Page=TEXT("Start");if(ViewModel)ViewModel->BeginProfileSelection();Render();Query(EPDFrontEndOperation::QuerySlots);}
void UPDFrontEndWidget::ShowJoinGame() {Page=TEXT("Join");Render();Query(EPDFrontEndOperation::QuerySessions);}
bool UPDFrontEndWidget::HandleScreenBackAction()
{
	if (ViewModel && ViewModel->bBusy) return true;
	if(Page==TEXT("Password")) {ClearPasswords();Page=TEXT("Join");if(ViewModel)ViewModel->CancelPendingJoin();Render();}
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
	if (ViewModel->Request(Request)) {ClearPasswords();}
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

void UPDFrontEndWidget::ShowTutorialDialog()
{
	const auto Class=LoadClass<UPDConfirmDialogWidget>(nullptr,TEXT("/Game/PADO/UI/Common/WBP_ConfirmDialog.WBP_ConfirmDialog_C"));
	auto* UI=GetOwningLocalPlayer() ? GetOwningLocalPlayer()->GetSubsystem<UPDUISubsystem>() : nullptr;
	auto* Dialog=Class && UI ? Cast<UPDConfirmDialogWidget>(UI->PushWidgetToLayer(EPDUILayer::Modal,Class)) : nullptr;
	if (!Dialog) return;
	// 버튼을 잘못 눌러 맵이 바로 바뀌지 않도록 한 번 묻는다. 기본 초점·Esc는 취소다.
	FPDConfirmDialogArgs Args;
	Args.Title=FrontEndText(TEXT("Tutorial.ConfirmTitle"));
	Args.Body=FrontEndText(TEXT("Tutorial.ConfirmBody"));
	Args.ConfirmText=FrontEndText(TEXT("Tutorial.ConfirmStart"));
	Args.CancelText=FrontEndText(TEXT("Button.Cancel"));
	Args.OnClosed=[Weak=TWeakObjectPtr<UPDFrontEndWidget>(this)](EPDConfirmDialogResult Result)
	{
		if (UPDFrontEndWidget* Self=Weak.Get(); Self && Result==EPDConfirmDialogResult::Confirmed) UPDTutorialSubsystem::StartTutorialFromMenu(Self);
	};
	Dialog->Setup(MoveTemp(Args));
}

void UPDFrontEndWidget::OpenSettings()
{
	if (!SettingsClass) SettingsClass=LoadClass<UCommonActivatableWidget>(nullptr,TEXT("/Game/PADO/UI/Settings/WBP_Settings.WBP_Settings_C"));
	if(auto* Player=GetOwningLocalPlayer()) if(auto* UI=Player->GetSubsystem<UPDUISubsystem>()) UI->PushWidgetToLayer(EPDUILayer::Menu,SettingsClass);
}
