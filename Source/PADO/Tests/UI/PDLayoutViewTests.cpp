// Copyright PADO. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "CommonActivatableWidget.h"
#include "CommonTextBlock.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/SVirtualWindow.h"
#include "Widgets/SNullWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/HittestGrid.h"
#include "AssetCompilingManager.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "UObject/UnrealType.h"
#include "UObject/StrongObjectPtr.h"
#include "ImageUtils.h"
#include "Serialization/BufferArchive.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLayoutViewTest,"PADO.UI.Layout.ScreenGeometry",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDLayoutViewTest::RunTest(const FString&)
{
	if (!FApp::CanEverRender()) { AddWarning(TEXT("Rendering unavailable: screen geometry was not verified")); return true; }
	ICommonInputModule::GetSettings().LoadData();
	auto* UISettings=GetMutableDefault<UUserInterfaceSettings>();const float PreviousScale=UISettings->ApplicationScale;UISettings->ApplicationScale=1.f;
	ON_SCOPE_EXIT {UISettings->ApplicationScale=PreviousScale;};
	auto* Instance=NewObject<UGameInstance>(GEngine); Instance->AddToRoot(); Instance->InitializeStandalone();
	ON_SCOPE_EXIT { auto* World=Instance->GetWorld();Instance->Shutdown();GEngine->DestroyWorldContext(World);World->DestroyWorld(false);Instance->RemoveFromRoot(); };
	FString Output; FParse::Value(FCommandLine::Get(),TEXT("UILayoutEvidenceDir="),Output);
	if (!Output.IsEmpty()) IFileManager::Get().MakeDirectory(*Output,true);
	TArray<FString> Rows={TEXT("Screen,Width,Height,UserScale,CloseX,CloseY,CloseWidth,CloseHeight")};
	struct FCase { FVector2D Size; float UserScale; };
	const FCase Cases[]={{{1920,1080},1},{{1280,720},1},{{1024,768},1},{{2560,1080},1},{{1920,1080},1.3f},{{1280,720},1.3f}};
	for (const TCHAR* Asset : {TEXT("Settings/WBP_Settings"),TEXT("FrontEnd/WBP_FrontEnd"),TEXT("Inventory/WBP_InventoryScreen"),
		TEXT("NPC/WBP_NPCTrade_Station"),TEXT("Station/WBP_StationHub"),TEXT("Map/WBP_MapScreen"),
		TEXT("Raid/WBP_RaidHUD"),TEXT("Raid/WBP_RaidResult"),TEXT("Journal/WBP_JournalLayout")})
	{
		const FString Path=FString(TEXT("/Game/PADO/UI/"))+Asset;
		const FString Name=FPaths::GetCleanFilename(Path);
		UClass* Class=LoadClass<UUserWidget>(nullptr,*(Path+TEXT(".")+Name+TEXT("_C")));
		if (!TestNotNull(Path,Class)) continue;
		TStrongObjectPtr<UUserWidget> Screen(CreateWidget<UUserWidget>(Instance,Class));
		if (!TestNotNull(TEXT("Screen instantiates"),Screen.Get())) continue;
		if (auto* Active=Cast<UCommonActivatableWidget>(Screen.Get()))
			FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(),TEXT("bIsBackHandler"))->SetPropertyValue_InContainer(Active,false);
		const auto Content=Screen->TakeWidget();
		for (const FCase& Case : Cases)
		{
			const float DPI=GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(FMath::RoundToInt(Case.Size.X),FMath::RoundToInt(Case.Size.Y)))*Case.UserScale;
			const auto Root=SNew(SDPIScaler).DPIScale(DPI)[Content];
			const auto Window=SNew(SVirtualWindow).Size(Case.Size);Window->SetAllowFastUpdate(false);Window->SetContent(Root);
			FSlateApplication::Get().RegisterVirtualWindow(Window);
			FHittestGrid Grid; FWidgetRenderer Renderer(false,true);
			TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
			Target->ClearColor=FLinearColor::Transparent; Target->InitCustomFormat(FMath::RoundToInt(Case.Size.X),FMath::RoundToInt(Case.Size.Y),PF_B8G8R8A8,true); Target->UpdateResourceImmediate(true);
			FAssetCompilingManager::Get().FinishAllCompilation();
			for (int32 Pass=0;Pass<3;++Pass)
			{
				FSlateApplication::Get().InvalidateAllWidgets(true);Window->InvalidateRootChildOrder();Window->InvalidateRootLayout();Window->ProcessWindowInvalidation();
				Renderer.DrawWindow(Target.Get(),Grid,Window,1.f,Case.Size,0.f,false);FlushRenderingCommands();
			}
			const FVector2D Local=Screen->GetPaintSpaceGeometry().GetLocalSize();
			TestTrue(Name+TEXT(" uses DPI-scaled available space"),Local.Equals(Case.Size/DPI,.5));
			UWidget* Close=Screen->GetWidgetFromName(TEXT("Button_Close"));
			if (!Close) Close=PDNPCDesigner::FindWidget(Screen.Get(),TEXT("CloseButton"));
			if (!Close) Close=Screen->GetWidgetFromName(TEXT("Button_MainStart"));
			FVector2D Position=FVector2D::ZeroVector,Size=FVector2D::ZeroVector;
			if (Close && Close->IsVisible())
			{
				const FGeometry& Geometry=Close->GetPaintSpaceGeometry();Position=Geometry.GetAbsolutePosition();Size=Geometry.GetAbsoluteSize();
				TestTrue(Name+TEXT(" close action remains inside the screen"),Position.X>=-.5&&Position.Y>=-.5&&Position.X+Size.X<=Case.Size.X+.5&&Position.Y+Size.Y<=Case.Size.Y+.5&&Size.X>1&&Size.Y>1);
				const auto Hit=Grid.GetBubblePath(Position+Size*.5,0,true);
				const auto ButtonSlate=Close->GetCachedWidget();
				TestTrue(Name+TEXT(" visible close action matches its hit area"),Hit.ContainsByPredicate([&](const FWidgetAndPointer& W){return W.Widget==ButtonSlate;}));
			}
			Rows.Add(FString::Printf(TEXT("%s,%d,%d,%.2f,%.2f,%.2f,%.2f,%.2f"),*Name,int32(Case.Size.X),int32(Case.Size.Y),Case.UserScale,Position.X,Position.Y,Size.X,Size.Y));
			if (!Output.IsEmpty())
			{
				FBufferArchive Bytes;
				TestTrue(TEXT("Screen image exports"),FImageUtils::ExportRenderTarget2DAsPNG(Target.Get(),Bytes)&&FFileHelper::SaveArrayToFile(Bytes,*(Output/FString::Printf(TEXT("%s-%dx%d-%d.png"),*Name,int32(Case.Size.X),int32(Case.Size.Y),FMath::RoundToInt(Case.UserScale*100)))));
			}
			Window->SetContent(SNullWidget::NullWidget);FSlateApplication::Get().UnregisterVirtualWindow(Window);
		}
	}
	if (!Output.IsEmpty()) FFileHelper::SaveStringArrayToFile(Rows,*(Output/TEXT("Geometry.csv")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSharedButtonVariantsTest,"PADO.UI.Layout.SharedButtonVariants",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDSharedButtonVariantsTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance=NewObject<UGameInstance>(GEngine);Instance->AddToRoot();Instance->InitializeStandalone();
	ON_SCOPE_EXIT {auto* World=Instance->GetWorld();Instance->Shutdown();GEngine->DestroyWorldContext(World);World->DestroyWorld(false);Instance->RemoveFromRoot();};
	for (const TCHAR* Path : {TEXT("Station/Controls/WBP_StationSecondary"),TEXT("Station/Controls/WBP_StationQuestButton"),
		TEXT("NPC/Crafting/WBP_CraftButton"),TEXT("NPC/Crafting/WBP_CraftActionButton"),TEXT("NPC/WBP_NPCCompactButton"),TEXT("NPC/WBP_NPCFilterButton"),TEXT("NPC/WBP_NPCPrimaryButton")})
	{
		const FString Package=FString(TEXT("/Game/PADO/UI/"))+Path;
		auto* Class=LoadClass<UPDButtonBase>(nullptr,*(Package+TEXT(".")+FPaths::GetCleanFilename(Package)+TEXT("_C")));
		if (!TestNotNull(Package,Class))continue;
		TestTrue(TEXT("Variant inherits the shared designer hierarchy"),Class->GetSuperClass()->GetPathName().StartsWith(TEXT("/Game/PADO/UI/Common/")));
		auto* Button=CreateWidget<UPDButtonBase>(Instance,Class);Button->TakeWidget();Button->SetButtonText(FText::FromString(TEXT("Shared label")));
		auto* Label=Cast<UCommonTextBlock>(Button->GetWidgetFromName(TEXT("Text_Label")));
		if(TestNotNull(TEXT("Inherited label binds to the existing native button"),Label))TestEqual(TEXT("Data reaches the shared visual"),Label->GetText().ToString(),FString(TEXT("Shared label")));
		TestNotNull(TEXT("Variant retains its CommonUI style"),Button->GetStyle());
	}
	return true;
}
#endif
