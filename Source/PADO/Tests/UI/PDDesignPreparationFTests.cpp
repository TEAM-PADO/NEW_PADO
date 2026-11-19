// Copyright PADO. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDTestWorldUtils.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Components/EditableTextBox.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Character/PDPlayerController.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Input/HittestGrid.h"
#include "Layout/WidgetPath.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SVirtualWindow.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/FrontEnd/PDFrontEndWidget.h"
#include "UI/FrontEnd/PDFrontEndViewModel.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/Station/PDStationPrepWidget.h"
#include "UI/Station/PDStationExitVoteWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace PDDesignF
{
	struct FFixture
	{
		UGameInstance* Instance;
		UWorld* World;
		UPDFrontEndWidget* Screen;
		UPDFrontEndViewModel* Model;
		TSharedPtr<SWidget> Slate;
		TSharedRef<SVirtualWindow> Window;
		TWeakPtr<SWidget> PreviousFocus;
		int32 Queries = 0;
		FWidgetRenderer Renderer;
		FFixture() : Window(SNew(SVirtualWindow).Size(FVector2D(1920,1080))), Renderer(false)
		{
			ICommonInputModule::GetSettings().LoadData();
			Instance=NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
			World=Instance->GetWorld();
			Screen = CreateWidget<UPDFrontEndWidget>(World, LoadClass<UPDFrontEndWidget>(nullptr, TEXT("/Game/PADO/UI/FrontEnd/WBP_FrontEnd.WBP_FrontEnd_C")));
			FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Screen,false);
			Model = NewObject<UPDFrontEndViewModel>(Screen);
			Model->bCanCreateSession = Model->bSupportsFriendsPassword = true;
			Model->OnNativeRequest.AddLambda([this](const FPDFrontEndRequest& Request)
			{
				if (Request.Operation == EPDFrontEndOperation::QuerySlots) ++Queries;
				TArray<FPDFrontEndSlot> Slots;
				for (int32 I=0; I<3; ++I)
				{
					auto& Slot = Slots.AddDefaulted_GetRef(); Slot.SlotIndex=I;
					Slot.bOccupied=I==0; Slot.DisplayName=FText::FromString(TEXT("UI fixture"));
				}
				Model->CompleteRequest(Request.RequestId,true,FText::GetEmpty(),Slots,{});
			});
			Screen->ViewModel = Model;
			Slate = Screen->TakeWidget();
			// Keep the test backend, then supply a real local player for activation/focus routing.
			auto* Viewport=NewObject<UGameViewportClient>(GEngine);
			Instance->GetWorldContext()->GameViewport=Viewport; Viewport->Init(*Instance->GetWorldContext(),Instance,false);
			FString Error; auto* Player=Instance->CreateLocalPlayer(0,Error,false); check(Player);
			auto* Controller=World->SpawnActor<APDPlayerController>();
			Controller->Player=Player; Player->PlayerController=Controller; Controller->SetAsLocalPlayerController();
			// Standalone test worlds have not initialized actors for play yet.
			bool bRegistered=false;
			for (auto It=World->GetPlayerControllerIterator(); It; ++It) bRegistered |= It->Get()==Controller;
			if (!bRegistered) World->AddController(Controller);
			Screen->SetPlayerContext(FLocalPlayerContext(Controller));
			Window->SetContent(Slate.ToSharedRef());
			Window->SetAllowFastUpdate(false);
			PreviousFocus = FSlateApplication::Get().GetKeyboardFocusedWidget();
			FSlateApplication::Get().RegisterVirtualWindow(Window);
		}
		~FFixture()
		{
			FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::Cleared);
			FSlateApplication::Get().UnregisterVirtualWindow(Window);
			Window->SetContent(SNullWidget::NullWidget); Slate.Reset();
			Screen->ViewModel=nullptr; Model->DeinitializeViewModel();
			if (auto Focus=PreviousFocus.Pin()) FSlateApplication::Get().SetKeyboardFocus(Focus,EFocusCause::SetDirectly);
			Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); Instance->RemoveFromRoot();
		}
		void Draw(FVector2D Size=FVector2D(1920,1080), float Scale=1.f)
		{
			TStrongObjectPtr<UTextureRenderTarget2D> Target(FWidgetRenderer::CreateTargetFor(Size,TF_Bilinear,false));
			Window->Resize(Size);
			for (int32 I=0; I<3; ++I)
			{
				++GFrameCounter;
				FSlateApplication::Get().InvalidateAllWidgets(true);
				Window->InvalidateRootChildOrder(); Window->InvalidateRootLayout(); Window->ProcessWindowInvalidation();
				Renderer.DrawWindow(Target.Get(),Window->GetHittestGrid(),Window,Scale,Size,.016f);
			}
		}
		FWidgetPath PathTo(TSharedRef<SWidget> Target, FVector2D Size=FVector2D(1920,1080), float Scale=1.f)
		{
			Window->SlatePrepass(Scale);
			FArrangedChildren Arranged(EVisibility::Visible);
			Arranged.AddWidget(FArrangedWidget(Window,FGeometry::MakeRoot(Size/Scale,FSlateLayoutTransform(Scale))));
			FWidgetPath Path(Window,Arranged);
			if (!Path.ExtendPathTo(FWidgetMatcher(Target),EVisibility::Visible)) return {};
			TArray<FWidgetAndPointer> PointerPath;
			for (int32 I=0; I<Path.Widgets.Num(); ++I) PointerPath.Emplace(Path.Widgets[I]);
			return FWidgetPath(PointerPath);
		}
		bool Click(const TCHAR* Name)
		{
			Draw();
			auto* Button=Cast<UPDButtonBase>(Screen->GetWidgetFromName(Name));
			auto* Internal=Button ? Cast<UCommonButtonInternalBase>(Button->GetRootWidget()) : nullptr;
			if (!Internal || !Internal->GetContent()) return false;
			FWidgetPath Path=PathTo(Internal->GetContent()->TakeWidget());
			if (!Path.IsValid()) return false;
			const FVector2D Point=Path.Widgets.Last().Geometry.GetAbsolutePositionAtCoordinates(FVector2D(.5f));
			FPointerEvent Down(0,Point,Point,TSet<FKey>{EKeys::LeftMouseButton},EKeys::LeftMouseButton,0.f,FModifierKeysState());
			FPointerEvent Up(0,Point,Point,TSet<FKey>{},EKeys::LeftMouseButton,0.f,FModifierKeysState());
			for (int32 I=0; I<Path.Widgets.Num(); ++I) Path.Widgets[I].Widget->OnMouseEnter(Path.Widgets[I].Geometry,Down);
			const bool bDown=FSlateApplication::Get().RoutePointerDownEvent(Path,Down).IsEventHandled();
			const bool bUp=FSlateApplication::Get().RoutePointerUpEvent(Path,Up).IsEventHandled();
			return bDown && bUp;
		}
		bool Accept(const TCHAR* Name, FKey Key)
		{
			Draw();
			auto* Button=Cast<UPDButtonBase>(Screen->GetWidgetFromName(Name));
			auto* Internal=Button ? Cast<UCommonButtonInternalBase>(Button->GetRootWidget()) : nullptr;
			if (!Internal || !Internal->GetContent()) return false;
			FWidgetPath Path=PathTo(Internal->GetContent()->TakeWidget());
			for (int32 I=Path.Widgets.Num()-1; I>=0; --I)
				if (Path.Widgets[I].Widget->SupportsKeyboardFocus())
				{
					FSlateApplication::Get().SetKeyboardFocus(Path.Widgets[I].Widget,EFocusCause::SetDirectly);
					const bool bDown=FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Key,FModifierKeysState(),0,false,0,0));
					const bool bUp=FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Key,FModifierKeysState(),0,false,0,0));
					return bDown && bUp;
				}
			return false;
		}
		int32 Page() const { return CastChecked<UWidgetSwitcher>(Screen->GetWidgetFromName(TEXT("Switcher_Pages")))->GetActiveWidgetIndex(); }
		void CreatePage()
		{
			Screen->ShowStartGame(); Click(TEXT("Button_SlotLoad")); Click(TEXT("Button_MultiCreate"));
		}
	};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPDDesignFInputTest,"PADO.UI.DesignPreparationF",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FPDDesignFInputTest::GetTests(TArray<FString>& Names,TArray<FString>& Commands) const
{
	for (const TCHAR* Name : {TEXT("RoutedInput"),TEXT("TextFocusAndReopen"),TEXT("ResolutionAndScale")}) { Names.Add(Name); Commands.Add(Name); }
}
bool FPDDesignFInputTest::RunTest(const FString& Case)
{
	if (!FApp::CanEverRender()) { AddError(TEXT("F input/geometry verification requires Slate rendering")); return false; }
	PDDesignF::FFixture F;
	if (Case==TEXT("RoutedInput"))
	{
		TestTrue(TEXT("Actual down/up routing reaches the authored main button"),F.Click(TEXT("Button_MainStart")));
		TestEqual(TEXT("Pointer click opens the saved Start page"),F.Page(),1);
		TestEqual(TEXT("One pointer click issues one slot query"),F.Queries,1);
		F.Screen->ShowMainMenu();
		TestTrue(TEXT("Keyboard accept traverses Slate and CommonUI"),F.Accept(TEXT("Button_MainStart"),EKeys::Enter));
		TestEqual(TEXT("Keyboard accept opens Start"),F.Page(),1);
		TestEqual(TEXT("Keyboard event is not double submitted"),F.Queries,2);
		F.Screen->ShowMainMenu();
		TestTrue(TEXT("Gamepad accept key traverses Slate and CommonUI"),F.Accept(TEXT("Button_MainStart"),EKeys::Gamepad_FaceButton_Bottom));
		TestEqual(TEXT("Gamepad accept opens Start"),F.Page(),1);
		TestEqual(TEXT("Gamepad event is not double submitted"),F.Queries,3);
	}
	else if (Case==TEXT("TextFocusAndReopen"))
	{
		F.CreatePage();
		if (!TestEqual(TEXT("Existing controls reach the Create page"),F.Page(),3)) return false;
		F.Draw();
		auto* Name=CastChecked<UEditableTextBox>(F.Screen->GetWidgetFromName(TEXT("RoomName")));
		Name->SetText(FText::GetEmpty());
		TestTrue(TEXT("Saved input takes real Slate focus"),FSlateApplication::Get().SetKeyboardFocus(Name->TakeWidget(),EFocusCause::SetDirectly));
		for (TCHAR Char : FString(TEXT("한글AB"))) FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Char,FModifierKeysState(),0,false));
		TestEqual(TEXT("Text events, rather than SetText, enter Korean and Latin characters"),Name->GetText().ToString(),FString(TEXT("한글AB")));
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Left,FModifierKeysState(),0,false,0,0));
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(EKeys::Left,FModifierKeysState(),0,false,0,0));
		const auto Focus=FSlateApplication::Get().GetKeyboardFocusedWidget();
		F.Model->SetStatus(FText::FromString(TEXT("Presentation refresh while typing")));
		TestTrue(TEXT("Status refresh retains the exact focused editable control"),Focus==FSlateApplication::Get().GetKeyboardFocusedWidget());
		FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(TEXT('X'),FModifierKeysState(),0,false));
		TestEqual(TEXT("Caret remains in the middle across a data refresh"),Name->GetText().ToString(),FString(TEXT("한글AXB")));
		// CommonUI can retain Slate in its pool. Exercise its actual activation lifecycle;
		// forcing protected ReleaseSlateResources while cached Slate is alive is a different operation.
		F.Screen->ActivateWidget(); F.Screen->DeactivateWidget();
		FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::Cleared);
		F.Window->SetContent(SNullWidget::NullWidget); F.Draw();
		F.Window->SetContent(F.Slate.ToSharedRef()); F.Screen->ActivateWidget();
		TestTrue(TEXT("Pooled reopen reuses the saved input instance"),Name==F.Screen->GetWidgetFromName(TEXT("RoomName")));
		const int32 Before=F.Queries;
		F.Screen->ShowMainMenu();
		TestTrue(TEXT("Reopened button still receives actual pointer input"),F.Click(TEXT("Button_MainStart")));
		TestEqual(TEXT("Reopening preserves input binding without duplicate requests"),F.Queries,Before+1);
		F.Screen->DeactivateWidget();
	}
	else
	{
		struct FSize { FVector2D Size; float Scale; };
		const FSize Sizes[]={{{1280,720},1.f},{{1280,720},1.5f},{{1920,1080},.75f},{{1920,1080},1.f},{{1920,1080},1.5f},{{2560,1440},1.25f}};
		const auto Fits=[&](UWidget* Widget,const FSize& V,const TCHAR* Label,bool bCheckHit=false)
		{
			if (!TestNotNull(Label,Widget)) return;
			// This renderer paints synchronously, without a Slate application Tick.
			const FGeometry& G=Widget->GetPaintSpaceGeometry();
			const FVector2D Start=G.GetAbsolutePosition(), End=G.LocalToAbsolute(G.GetLocalSize());
			TestTrue(FString::Printf(TEXT("%s fits %.0fx%.0f at %.2f: %.1f,%.1f - %.1f,%.1f"),Label,V.Size.X,V.Size.Y,V.Scale,Start.X,Start.Y,End.X,End.Y),
				G.GetLocalSize().X>0 && G.GetLocalSize().Y>0 && Start.X>=-1 && Start.Y>=-1 && End.X<=V.Size.X+1 && End.Y<=V.Size.Y+1);
			if (bCheckHit)
			{
				const auto Hit=F.Window->GetHittestGrid().GetBubblePath((Start+End)*.5,0,true);
				const auto Target=Widget->GetCachedWidget();
				TestTrue(FString(Label)+TEXT(" has a matching visible input region"),Hit.ContainsByPredicate([&](const FWidgetAndPointer& W){return W.Widget==Target;}));
			}
		};
		auto* Prep=CreateWidget<UPDStationPrepWidget>(F.World);
		auto* Vote=CreateWidget<UPDStationExitVoteWidget>(F.World);
		auto* Map=CreateWidget<UPDMapScreenWidget>(F.World,LoadClass<UPDMapScreenWidget>(nullptr,TEXT("/Game/PADO/UI/Map/WBP_MapScreen.WBP_MapScreen_C")));
		const auto PrepSlate=Prep->TakeWidget(), VoteSlate=Vote->TakeWidget(), MapSlate=Map->TakeWidget();
		// Layer stacks activate these in production; the standalone renderer must do so too.
		Prep->ActivateWidget(); Vote->ActivateWidget();
		for (const FSize& V : Sizes)
		{
			F.Window->SetContent(F.Slate.ToSharedRef()); F.Screen->ShowMainMenu(); F.Draw(V.Size,V.Scale);
			Fits(F.Screen->GetWidgetFromName(TEXT("Button_MainStart")),V,TEXT("Main start"));
			F.CreatePage(); F.Draw(V.Size,V.Scale);
			for (const TCHAR* Name : {TEXT("RoomName"),TEXT("Button_RoomCreate"),TEXT("Button_CreateBack")}) Fits(F.Screen->GetWidgetFromName(Name),V,Name);
			F.Screen->ShowJoinGame(); F.Draw(V.Size,V.Scale);
			for (const TCHAR* Name : {TEXT("SessionSearch"),TEXT("Button_SessionRefresh"),TEXT("Button_JoinBack")}) Fits(F.Screen->GetWidgetFromName(Name),V,Name);
			F.Window->SetContent(PrepSlate); F.Draw(V.Size,V.Scale);
			Fits(CastChecked<UUserWidget>(Prep->GetRootWidget())->GetWidgetFromName(TEXT("MainPanel")),V,TEXT("Preparation panel"));
			Fits(CastChecked<UUserWidget>(Prep->GetRootWidget())->GetWidgetFromName(TEXT("CloseButton")),V,TEXT("Preparation close"),true);
			F.Window->SetContent(VoteSlate); F.Draw(V.Size,V.Scale);
			Fits(CastChecked<UUserWidget>(Vote->GetRootWidget())->GetWidgetFromName(TEXT("Size_Vote")),V,TEXT("Exit vote panel"));
			Fits(CastChecked<UUserWidget>(Vote->GetRootWidget())->GetWidgetFromName(TEXT("VoteCloseButton")),V,TEXT("Exit vote close"),true);
			F.Window->SetContent(MapSlate); F.Draw(V.Size,V.Scale);
			Fits(Map->GetWidgetFromName(TEXT("MapViewport")),V,TEXT("Map viewport"));
		}
		F.Window->SetContent(F.Slate.ToSharedRef());
	}
	return true;
}
#endif
