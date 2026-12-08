// Copyright PADO. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Tests/PDTestWorldUtils.h"
#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "UI/FrontEnd/PDMultiplayerWidget.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/EditableTextBox.h"
#include "Components/SizeBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Slate/WidgetRenderer.h"
#include "ImageUtils.h"
#include "Serialization/BufferArchive.h"
#include "ImageCore.h"
#include "RenderingThread.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif
#include "UObject/UnrealType.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPDFrontEndAuthoredViewTest, "PADO.UI.FrontEnd.AuthoredView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FPDFrontEndAuthoredViewTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const TCHAR* Name : {TEXT("LayoutAndInputs"), TEXT("ProfilesAndRecovery"), TEXT("SessionPrototype"), TEXT("NativeCompatibility"), TEXT("StationPanelPresentation")})
	{
		Names.Add(Name);
		Commands.Add(Name);
	}
}
bool FPDFrontEndAuthoredViewTest::RunTest(const FString& Case)
{
	ICommonInputModule::GetSettings().LoadData();
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Authored frontend test world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Class = LoadClass<UPDFrontEndWidget>(nullptr, TEXT("/Game/PADO/UI/FrontEnd/WBP_FrontEnd.WBP_FrontEnd_C"));
	if (!TestNotNull(TEXT("Reuse the existing frontend asset"), Class)) return false;
	auto* Screen = CreateWidget<UPDFrontEndWidget>(World, Class);
	auto* VM = NewObject<UPDFrontEndViewModel>(Screen);
	TArray<FPDFrontEndRequest> Requests;
	VM->OnNativeRequest.AddLambda([&Requests](const FPDFrontEndRequest& Request) { Requests.Add(Request); });
	Screen->ViewModel = VM;
	FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(), TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen, false);
	const auto Slate = Screen->TakeWidget();
	ON_SCOPE_EXIT { Screen->ViewModel=nullptr; VM->DeinitializeViewModel(); };
	VM->bCanCreateSession = VM->bSupportsFriendsPassword = true;
	const auto Click = [&](const TCHAR* Name)
	{
		auto* Button=Screen->FindButton(Name);
		if (TestNotNull(FString(TEXT("Authored action "))+Name, Button)) Button->OnClicked().Broadcast();
	};
	const auto Count = [&]
	{
		int32 Value=0;
		Screen->WidgetTree->ForEachWidget([&](UWidget*) { ++Value; });
		return Value;
	};
	const int32 OriginalCount = Count();
	if (Case==TEXT("LayoutAndInputs"))
	{
		TestEqual(TEXT("One saved WBP owns all six pages"), Screen->Switcher_Pages->GetChildrenCount(), 6);
		const TPair<const TCHAR*, EPDUIChromeButton> Buttons[] = {
			{TEXT("Button_MainStart"), EPDUIChromeButton::FrontEndPrimary},
			{TEXT("Button_MainTutorial"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_MainOptions"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_MainQuit"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_SlotLoad"), EPDUIChromeButton::FrontEndPrimary},
			{TEXT("Button_SlotCreate"), EPDUIChromeButton::FrontEndPrimary},
			{TEXT("Button_SlotDelete"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_SlotRefresh"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_MainBack"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_StartBack"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_MultiCreate"), EPDUIChromeButton::FrontEndPrimary},
			{TEXT("Button_MultiJoin"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_MultiBack"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_RoomCreate"), EPDUIChromeButton::FrontEndPrimary},
			{TEXT("Button_RoomPublic"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_RoomFriends"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_CreateBack"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_JoinContinue"), EPDUIChromeButton::FrontEndPrimary},
			{TEXT("Button_JoinCancel"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_JoinRetryCleanup"), EPDUIChromeButton::FrontEndPrimary},
			{TEXT("Button_JoinRecoveryCancel"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_JoinBack"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_SessionSearch"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_SessionRefresh"), EPDUIChromeButton::FrontEndSecondary},
			{TEXT("Button_PasswordJoin"), EPDUIChromeButton::FrontEndPrimary},
			{TEXT("Button_PasswordBack"), EPDUIChromeButton::FrontEndSecondary},
		};
		for (const auto& [Name, Role] : Buttons)
		{
			auto* Button = Screen->FindButton(Name);
			if (!TestNotNull(FString(TEXT("Authored front-end button ")) + Name, Button)) continue;
			const auto Expected = FPDUIChromeBindings::ResolveButton(*Button, Role);
			TestTrue(FString(TEXT("Placed front-end button follows the shared style ")) + Name,
				Expected && Button->GetStyle() && Button->GetStyle()->GetClass() == Expected.Get());
		}
		auto* Template = CastChecked<UWidgetBlueprintGeneratedClass>(Class)->GetWidgetTreeArchetype();
		TestNotNull(TEXT("Saved input control, not a runtime fallback"), Template->FindWidget(TEXT("RoomName")));
		auto* Input=Screen->RoomName.Get();
		auto* CreateSecret=Screen->CreatePassword.Get();
		auto* JoinSecret=Screen->JoinPassword.Get();
		auto* Search=Screen->SessionSearch.Get();
		Screen->Page=TEXT("Create"); Screen->Render();
		const auto ClickAccess = [&](const TCHAR* Name, bool bFriends)
		{
			auto* Button=Screen->FindButton(Name);
			auto* InputButton=Cast<UButton>(Button->WidgetTree->RootWidget);
			if (!TestNotNull(TEXT("Room access uses real CommonUI click processing"),InputButton)) return;
			InputButton->OnClicked.Broadcast();
			TestTrue(TEXT("Room access keeps exactly the requested selection after click processing"),
				Screen->FindButton(TEXT("Button_RoomFriends"))->GetSelected()==bFriends
				&& Screen->FindButton(TEXT("Button_RoomPublic"))->GetSelected()!=bFriends);
		};
		ClickAccess(TEXT("Button_RoomFriends"),true);
		ClickAccess(TEXT("Button_RoomPublic"),false);
		ClickAccess(TEXT("Button_RoomPublic"),false);
		ClickAccess(TEXT("Button_RoomFriends"),true);
		ClickAccess(TEXT("Button_RoomFriends"),true);
		ClickAccess(TEXT("Button_RoomPublic"),false);
		Input->SetText(FText::FromString(TEXT("한글 room draft")));
		Click(TEXT("Button_RoomFriends"));
		CreateSecret->SetText(FText::FromString(TEXT("Test1234")));
		VM->SetStatus(FText::FromString(TEXT("asynchronous presentation update")));
		TestTrue(TEXT("Status updates preserve every input instance"), Input==Screen->RoomName && CreateSecret==Screen->CreatePassword && JoinSecret==Screen->JoinPassword && Search==Screen->SessionSearch);
		TestEqual(TEXT("Typed room name survives state updates"), Input->GetText().ToString(), FString(TEXT("한글 room draft")));
		TestEqual(TEXT("Typed creation password survives state updates"), CreateSecret->GetText().ToString(), FString(TEXT("Test1234")));
		Click(TEXT("Button_RoomPublic"));
		TestTrue(TEXT("Public access clears the hidden password and draft"), CreateSecret->GetText().IsEmpty() && Screen->DraftPassword.IsEmpty() && !Screen->Panel_CreatePassword->IsVisible());
		Click(TEXT("Button_RoomFriends"));
		CreateSecret->SetText(FText::FromString(TEXT("Test1234")));
		Click(TEXT("Button_RoomCreate"));
		TestTrue(TEXT("Authored create action forwards the existing request"), Requests.Num()==1 && Requests.Last().Operation==EPDFrontEndOperation::StartGame && Requests.Last().RoomName==TEXT("한글 room draft") && Requests.Last().Password==TEXT("Test1234") && Requests.Last().bFriendsOnly);
		TestTrue(TEXT("Accepted requests clear both authored secret inputs"), CreateSecret->GetText().IsEmpty() && JoinSecret->GetText().IsEmpty());
		TestTrue(TEXT("Busy state protects editing and back navigation"), Input->GetIsReadOnly() && !Screen->FindButton(TEXT("Button_CreateBack"))->GetIsEnabled());
		VM->CompleteRequest(Requests.Last().RequestId,false,FText::GetEmpty(),{},{});
		auto* Size=CastChecked<USizeBox>(Screen->GetWidgetFromName(TEXT("Size_PageStart")));
		auto* Border=CastChecked<UBorder>(Screen->GetWidgetFromName(TEXT("Border_PageStart")));
		auto* Title=CastChecked<UCommonTextBlock>(Screen->GetWidgetFromName(TEXT("Text_StartTitle")));
		Size->SetWidthOverride(1234.f);
		Border->SetPadding(FMargin(7.f,11.f));
		auto Font=Title->GetFont(); Font.Size=37.f; Title->SetFont(Font);
		for (const TCHAR* Page : {TEXT("Main"),TEXT("Start"),TEXT("Multi"),TEXT("Create"),TEXT("Join"),TEXT("Password")})
		{
			Screen->Page=Page; Screen->Render();
			TestEqual(TEXT("Changing pages never adds fixed widgets"), Count(), OriginalCount);
		}
		TestEqual(TEXT("Runtime never overwrites authored page width"), Size->GetWidthOverride(), 1234.f);
		TestTrue(TEXT("Runtime never overwrites authored window padding"), Border->GetPadding()==FMargin(7.f,11.f));
		TestEqual(TEXT("Runtime never overwrites authored title font"), Title->GetFont().Size, 37.f);
	}
	else if (Case==TEXT("ProfilesAndRecovery"))
	{
		FPDFrontEndSlot Occupied; Occupied.SlotIndex=1; Occupied.bOccupied=true; Occupied.bReadable=false;
		Occupied.DisplayName=FText::FromString(TEXT("unreadable profile")); Occupied.Description=FText::FromString(TEXT("existing reason"));
		VM->Slots={Occupied}; VM->bSlotsKnown=true;
		Screen->Page=TEXT("Start"); Screen->Render();
		Click(TEXT("Button_Profile1"));
		TestTrue(TEXT("Unreadable profiles keep delete but disable load"), Screen->Panel_SlotOccupied->IsVisible() && !Screen->FindButton(TEXT("Button_SlotLoad"))->GetIsEnabled() && Screen->FindButton(TEXT("Button_SlotDelete"))->GetIsEnabled());
		TestFalse(TEXT("Unreadable profiles hide the save time"), Screen->Text_SlotLastSaved->IsVisible());
		Click(TEXT("Button_Profile2"));
		TestTrue(TEXT("Empty profile uses the authored create action"), Screen->Panel_SlotEmpty->IsVisible() && !Screen->Panel_SlotOccupied->IsVisible());
		Click(TEXT("Button_SlotCreate"));
		TestTrue(TEXT("Profile action preserves the actual selected slot"), Requests.Num()==1 && Requests.Last().Operation==EPDFrontEndOperation::CreateSlot && Requests.Last().SlotIndex==2);
		VM->CompleteRequest(Requests.Last().RequestId,false,FText::GetEmpty(),{},{});
		Screen->Page=TEXT("Password"); VM->bJoinCleanupFailed=true; Screen->Render();
		TestTrue(TEXT("Cleanup failure reuses the authored recovery panel"), Screen->Switcher_Pages->GetActiveWidgetIndex()==4 && Screen->Panel_JoinRecovery->IsVisible() && !Screen->Panel_JoinNormal->IsVisible());
		TestTrue(TEXT("Recovery only focuses its visible enabled action"), Screen->FocusButton==Screen->FindButton(TEXT("Button_JoinRetryCleanup")));
		VM->bJoinCleanupFailed=false; Screen->Render();
		TestEqual(TEXT("Password page returns after cleanup state clears"), Screen->Switcher_Pages->GetActiveWidgetIndex(), 5);
		Screen->JoinPassword->SetText(FText::FromString(TEXT("Test1234")));
		Screen->NativeOnHandleBackAction();
		TestTrue(TEXT("Password cancellation clears both secret inputs and returns to join"), Screen->Page==FName(TEXT("Join")) && Screen->CreatePassword->GetText().IsEmpty() && Screen->JoinPassword->GetText().IsEmpty());
	}
	else if (Case==TEXT("SessionPrototype"))
	{
		Screen->Page=TEXT("Join"); Screen->Render();
		auto* PrototypeSlot=CastChecked<UVerticalBoxSlot>(Screen->SessionRowTemplate->Slot);
		PrototypeSlot->SetPadding(FMargin(3.f,5.f,7.f,19.f));
		auto* RowStyle=LoadClass<UCommonButtonStyle>(nullptr,TEXT("/Game/PADO/UI/Settings/BP_PDSettingsButtonStyle.BP_PDSettingsButtonStyle_C"));
		if (!TestNotNull(TEXT("Reuse an existing common button style"),RowStyle)) return false;
		Screen->SessionRowTemplate->SetPresentationStyle(RowStyle);
		Screen->SessionRowTemplate->SetRenderOpacity(.6f);
		FPDFrontEndSession Entry; Entry.SessionId=TEXT("source-session"); Entry.DisplayName=FText::FromString(TEXT("prototype room"));
		VM->Sessions={Entry}; VM->bSessionsKnown=true;
		Screen->Render();
		auto* Row=CastChecked<UPDButtonBase>(Screen->SessionResults->GetChildAt(0));
		TestTrue(TEXT("Repeated row uses the saved prototype class"), Row!=Screen->SessionRowTemplate && Row->GetClass()==Screen->SessionRowTemplate->GetClass());
		TestTrue(TEXT("Repeated row copies authored padding"), CastChecked<UVerticalBoxSlot>(Row->Slot)->GetPadding()==PrototypeSlot->GetPadding());
		TestEqual(TEXT("Repeated row copies authored opacity"), Row->GetRenderOpacity(), .6f);
		Row->TakeWidget();
		TestTrue(TEXT("Repeated row keeps the prototype's explicit button style"),Row->GetStyle() && Row->GetStyle()->GetClass()==RowStyle);
		TestTrue(TEXT("Repeated row initializes its existing common button view"), Row->GetWidgetFromName(TEXT("Text_Label"))!=nullptr);
		Row->OnClicked().Broadcast();
		TestTrue(TEXT("Prototype row forwards the original session identity"), Requests.Num()==1 && Requests.Last().Destination==Entry.SessionId);
	}
	else if (Case==TEXT("StationPanelPresentation"))
	{
		FPDFrontEndSlot Saved; Saved.bOccupied=true; Saved.DisplayName=UPDFrontEndViewModel::Text(TEXT("Slots.Saved"));
		Saved.LastSavedAtUtc=FDateTime(2026,11,11,13,18,0);
		auto Unfinished=Saved; Unfinished.SlotIndex=1; Unfinished.bHasUnfinishedRaid=true;
		Unfinished.Description=UPDFrontEndViewModel::Text(TEXT("Slots.UnfinishedRaid"));
		FPDFrontEndSlot Empty; Empty.SlotIndex=2;
		VM->Slots={Saved,Unfinished,Empty}; VM->bSlotsKnown=true; VM->bProfileSelected=true;
		for (int32 Index=0;Index<12;++Index)
		{
			FPDFrontEndSession Room; Room.SessionId=FString::Printf(TEXT("design-fixture-%d"),Index);
			Room.DisplayName=FText::FromString(Index==1 ? TEXT("천천히 같이 원정 갈 분들을 환영합니다 · 긴 방 이름 표시 확인") : FString::Printf(TEXT("함께하는 원정 %02d"),Index+1));
			Room.Players=Index==3 ? 4 : 1+Index%3; Room.bRequiresPassword=Index==2; Room.bCanJoin=Index!=4;
			VM->Sessions.Add(Room);
		}
		VM->bSessionsKnown=true;
		Screen->Page=TEXT("Join"); Screen->Render();
		auto* Row=CastChecked<UPDButtonBase>(Screen->SessionResults->GetChildAt(2)); Row->TakeWidget();
		auto* CountLabel=Cast<UCommonTextBlock>(Row->GetWidgetFromName(TEXT("Text_Players")));
		auto* AccessLabel=Cast<UCommonTextBlock>(Row->GetWidgetFromName(TEXT("Text_Access")));
		if (!TestNotNull(TEXT("Room row exposes real count column"),CountLabel) || !TestNotNull(TEXT("Room row exposes access column"),AccessLabel)) return false;
		TestEqual(TEXT("Count column uses existing players and capacity"),CountLabel->GetText().ToString(),FString(TEXT("3 / 4")));
		TestEqual(TEXT("Protected room label matches password policy"),AccessLabel->GetText().ToString(),UPDFrontEndViewModel::Text(TEXT("Room.ProtectedShort")).ToString());
		TestFalse(TEXT("Full room is disabled"),Screen->SessionResults->GetChildAt(3)->GetIsEnabled());
		TestFalse(TEXT("Unavailable room is disabled"),Screen->SessionResults->GetChildAt(4)->GetIsEnabled());
		auto* Scroll=Cast<UScrollBox>(Screen->GetWidgetFromName(TEXT("Scroll_Sessions")));
		if (!TestNotNull(TEXT("Room rows live in a real scroll view"),Scroll)) return false;
		if (!FApp::CanEverRender()) return true;
		TestTrue(TEXT("Menu fixture keeps its background mode"),Screen->bUseMenuBackground);
		auto* Background=Cast<UTexture2D>(Screen->Image_Background->GetBrush().GetResourceObject());
		if (!TestNotNull(TEXT("Saved view hard-references its station backdrop"),Background)) return false;
#if WITH_EDITOR
		// A test run on its own must wait for newly loaded texture/material asset compilation.
		FAssetCompilingManager::Get().FinishAllCompilation();
#endif
		Background->SetForceMipLevelsToBeResident(30.f); Background->WaitForStreaming();
		FlushRenderingCommands();
		if (!TestNotNull(TEXT("Station backdrop has a ready render resource"),Background->GetResource())) return false;
		FWidgetRenderer Renderer(true);
		const FString Folder=FPaths::ProjectSavedDir()/TEXT("FrontEndA/20261112/Screens");
		IFileManager::Get().MakeDirectory(*Folder,true);
		const auto Capture=[&](const TCHAR* Name,const FVector2D Size)
		{
			Screen->Render();
			if (FString(Name)==TEXT("MainWithoutShade")) Screen->GetWidgetFromName(TEXT("Image_MenuShade"))->SetVisibility(ESlateVisibility::Collapsed);
			// Each capture uses a fresh virtual window. Drop cached clipping from the previous one.
			TFunction<void(UUserWidget*)> InvalidateTree;
			InvalidateTree=[&](UUserWidget* Owner)
			{
				Owner->WidgetTree->ForEachWidget([&](UWidget* Widget)
				{
					Widget->InvalidateLayoutAndVolatility();
					if (auto Cached=Widget->GetCachedWidget()) Cached->Invalidate(EInvalidateWidgetReason::Paint);
					if (auto* Child=Cast<UUserWidget>(Widget)) if (Child->WidgetTree) InvalidateTree(Child);
				});
			};
			InvalidateTree(Screen);
			// Slate supplies the sRGB conversion; a linear target avoids applying it twice.
			auto* Target=FWidgetRenderer::CreateTargetFor(Size,TF_Bilinear,false);
			if (!TestNotNull(TEXT("Station frontend render target"),Target)) return;
			Renderer.DrawWidget(Target,Slate,Size,0.f);
			// Standalone paints over successive frames; warm newly registered Slate textures here too.
			FlushRenderingCommands();
			InvalidateTree(Screen);
			Renderer.DrawWidget(Target,Slate,Size,0.f);
			TArray<FColor> Pixels;
			FReadSurfaceDataFlags Flags(RCM_UNorm); Flags.SetLinearToGamma(false);
			if (!TestTrue(TEXT("Native frontend pixels are readable"),Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags))) return;
			TArray64<uint8> Bytes;
			const FImageView Image(Pixels.GetData(),FMath::RoundToInt(Size.X),FMath::RoundToInt(Size.Y),EGammaSpace::sRGB);
			TestTrue(TEXT("Native frontend capture saved"),FImageUtils::CompressImage(Bytes,TEXT("png"),Image) && FFileHelper::SaveArrayToFile(Bytes,*(Folder/FString::Printf(TEXT("%s-%d.png"),Name,FMath::RoundToInt(Size.X)))));
			if (FString(Name)==TEXT("Main"))
			{
				uint8 Minimum=255,Maximum=0;
				for (int32 Y=400;Y<=800;Y+=100) for (int32 X=200;X<=900;X+=100)
				{
					const auto Pixel=Pixels[FMath::RoundToInt(Y*Size.Y/1080.)*FMath::RoundToInt(Size.X)+FMath::RoundToInt(X*Size.X/1920.)];
					Minimum=FMath::Min(Minimum,Pixel.R); Maximum=FMath::Max(Maximum,Pixel.R);
				}
				TestTrue(TEXT("Station backdrop is visible rather than a flat missing image"),Maximum-Minimum>20);
			}
			if (Screen->Page!=TEXT("Main"))
			{
				auto* Body=Screen->GetWidgetFromName(FName(*(TEXT("Border_Page")+Screen->Page.ToString())));
				auto* Back=Screen->FindButton(FName(*(TEXT("Button_")+Screen->Page.ToString()+TEXT("Back"))));
				const auto& B=Body->GetCachedGeometry(); const auto& F=Back->GetCachedGeometry();
				const auto Bottom=B.LocalToAbsolute(B.GetLocalSize());
				TestTrue(TEXT("Right panel leaves footer space at both resolutions"),Bottom.Y<F.GetAbsolutePosition().Y && Bottom.X<=Size.X+1.f);
			}
		};
		for (const FVector2D Size : {FVector2D(1920,1080),FVector2D(1280,720)})
		{
			Screen->Page=TEXT("Main"); Capture(TEXT("MainWithoutShade"),Size);
			for (const TCHAR* Page : {TEXT("Main"),TEXT("Start"),TEXT("Multi"),TEXT("Create"),TEXT("Join"),TEXT("Password")})
			{
				Screen->Page=Page; Screen->SelectedSession=VM->Sessions[2].SessionId; Capture(Page,Size);
			}
			Screen->Page=TEXT("Create"); Screen->bFriendsOnly=true; Capture(TEXT("CreateProtected"),Size); Screen->bFriendsOnly=false;
			Screen->Page=TEXT("Start"); Screen->SelectedSlot=1; Capture(TEXT("Unfinished"),Size);
			VM->Slots[1].bReadable=false; VM->Slots[1].Description=UPDFrontEndViewModel::Text(TEXT("Slots.UnreadableHint"));
			Capture(TEXT("Unreadable"),Size);
			TestTrue(TEXT("Unreadable slot stays occupied with load disabled"),Screen->Panel_SlotOccupied->IsVisible() && !Screen->FindButton(TEXT("Button_SlotLoad"))->GetIsEnabled());
			VM->Slots[1]=Unfinished; Screen->SelectedSlot=2; Capture(TEXT("Empty"),Size);
			Screen->SelectedSlot=0; VM->bSlotsKnown=false; Capture(TEXT("Checking"),Size);
			auto* UnknownMeta=Cast<UCommonTextBlock>(Screen->FindButton(TEXT("Button_Profile0"))->GetWidgetFromName(TEXT("Text_Secondary")));
			TestTrue(TEXT("A finished failed query does not keep claiming it is loading"),UnknownMeta && UnknownMeta->GetText().IsEmpty());
			VM->bSlotsKnown=true;
			Screen->Page=TEXT("Join"); Screen->DraftSessionSearch=TEXT("no room matches"); Capture(TEXT("NoMatches"),Size); Screen->DraftSessionSearch.Reset();
			VM->bJoinCleanupFailed=true; Capture(TEXT("Recovery"),Size); VM->bJoinCleanupFailed=false;
			Screen->Page=TEXT("Multi"); VM->bPendingJoinReady=true; Capture(TEXT("Pending"),Size); VM->bPendingJoinReady=false;
			Screen->Page=TEXT("Create"); VM->bSupportsFriendsPassword=false; Capture(TEXT("Unsupported"),Size); VM->bSupportsFriendsPassword=true;
			Screen->Page=TEXT("Join"); VM->bBusy=true; VM->StatusText=UPDFrontEndViewModel::Text(TEXT("Status.Working")); Capture(TEXT("Busy"),Size); VM->bBusy=false; VM->StatusText=FText::GetEmpty();
		}
	}
	else if (Case==TEXT("NativeCompatibility"))
	{
		auto* Native=CreateWidget<UPDMultiplayerWidget>(World);
		FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Native,false);
		Native->ViewModel=VM;
		const auto NativeSlate=Native->TakeWidget();
		TestTrue(TEXT("Native compatibility host reuses all authored pages"), Native->Switcher_Pages && Native->Switcher_Pages->GetChildrenCount()==6 && Native->Page==FName(TEXT("Multi")));
		TestTrue(TEXT("In-game compatibility host selects the authored dim layer"), Native->Image_InGameDim->IsVisible() && !Native->Image_Background->IsVisible());
		Native->ViewModel=nullptr;
		if (FApp::CanEverRender())
		{
			FWidgetRenderer Renderer(false);
			const FString Folder=FPaths::ProjectSavedDir()/TEXT("Automation/FrontEndAuthored");
			IFileManager::Get().MakeDirectory(*Folder,true);
			for (const TCHAR* Page : {TEXT("Main"),TEXT("Start"),TEXT("Multi"),TEXT("Create"),TEXT("Join"),TEXT("Password")})
			{
				Screen->Page=Page; Screen->Render();
				auto* Target=Renderer.DrawWidget(Slate,FVector2D(1600,900));
				if (!TestNotNull(TEXT("Authored page renders"),Target)) return false;
				Renderer.DrawWidget(Target,Slate,FVector2D(1600,900),0.f);
				auto* Back=Screen->FindButton(FName(*(TEXT("Button_")+FString(Page)+TEXT("Back"))));
				TestEqual(TEXT("Active authored footer visibility follows navigation"),Back->IsVisible(),FString(Page)!=TEXT("Main"));
				if (Back->IsVisible())
					TestTrue(FString(Page)+TEXT(" footer is arranged"),Back->GetCachedGeometry().GetLocalSize().Y>0.f);
				FBufferArchive Bytes;
				TestTrue(TEXT("Authored page capture"),FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes) && FFileHelper::SaveArrayToFile(Bytes,*(Folder/(FString(Page)+TEXT(".png")))));
			}
		}
	}
	return true;
}
#endif
