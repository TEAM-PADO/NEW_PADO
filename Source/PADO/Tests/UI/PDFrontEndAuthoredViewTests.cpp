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
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Slate/WidgetRenderer.h"
#include "ImageUtils.h"
#include "Serialization/BufferArchive.h"
#include "UObject/UnrealType.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPDFrontEndAuthoredViewTest, "PADO.UI.FrontEnd.AuthoredView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FPDFrontEndAuthoredViewTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const TCHAR* Name : {TEXT("LayoutAndInputs"), TEXT("ProfilesAndRecovery"), TEXT("SessionPrototype"), TEXT("NativeCompatibility")})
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
