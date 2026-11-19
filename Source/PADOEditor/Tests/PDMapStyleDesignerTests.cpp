#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Core/Raid/PDRaidExtractionPoint.h"
#include "Map/PDMapData.h"
#include "UI/PDUISettings.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Engine/DataTable.h"
#include "UObject/UnrealType.h"
#include "Tests/PDTestWorldUtils.h"
#include "UI/Map/PDMapScreenWidget.h"
#include "UI/Map/PDMapStyle.h"
#include "UI/Map/PDMapStylePreviewWidget.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "Slate/WidgetRenderer.h"
#include "ImageUtils.h"
#include "RenderingThread.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "UObject/StrongObjectPtr.h"
#include "Serialization/BufferArchive.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDMapStyleDesignerTest,"PADO.UI.MapStyle.DesignerToRuntime",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDMapStyleDesignerTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Source=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/PADO/UI/Map/WBP_MapScreen.WBP_MapScreen"));
	if(!TestNotNull(TEXT("Authored map blueprint"),Source))return false;
	const auto Name=MakeUniqueObjectName(GetTransientPackage(),UWidgetBlueprint::StaticClass(),TEXT("MapStyleDesignerTest"));
	TStrongObjectPtr<UWidgetBlueprint> Blueprint(CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Source->ParentClass,GetTransientPackage(),Name,BPTYPE_Normal,UWidgetBlueprint::StaticClass(),UWidgetBlueprintGeneratedClass::StaticClass())));
	if(Blueprint->WidgetTree)Blueprint->WidgetTree->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
	Blueprint->WidgetTree=DuplicateObject<UWidgetTree>(Source->WidgetTree,Blueprint.Get(),TEXT("WidgetTree"));
	Blueprint->WidgetVariableNameToGuidMap=Source->WidgetVariableNameToGuidMap;
	auto* Badge=Cast<UBorder>(Blueprint->WidgetTree->FindWidget(TEXT("NorthBadge")));
	auto* North=Cast<UTextBlock>(Blueprint->WidgetTree->FindWidget(TEXT("Text_North")));
	auto* Template=Cast<UBorder>(Blueprint->WidgetTree->FindWidget(TEXT("QuestEntryTemplate")));
	if(!TestNotNull(TEXT("Designer badge"),Badge)||!TestNotNull(TEXT("Designer text"),North)||!TestNotNull(TEXT("Designer quest template"),Template))return false;
	auto BadgeBrush=Badge->Background;BadgeBrush.DrawAs=ESlateBrushDrawType::Image;
	BadgeBrush.SetResourceObject(LoadObject<UTexture2D>(nullptr,TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture")));
	BadgeBrush.TintColor=FLinearColor(1,0,1,1);Badge->SetBrush(BadgeBrush);Badge->SetBrushColor(FLinearColor::White);
	auto Font=North->GetFont();Font.Size=29.5f;North->SetFont(Font);North->SetColorAndOpacity(FSlateColor(FLinearColor(0,1,0,1)));
	const FMargin EditedPadding(23,19,17,13);Template->SetPadding(EditedPadding);
	if(auto* Area=Blueprint->WidgetTree->FindWidget(TEXT("BodySwitcher")))
		if(auto* Slot=Cast<UCanvasPanelSlot>(Area->Slot)){auto Offsets=Slot->GetOffsets();Offsets.Left+=21;Offsets.Top+=17;Offsets.Right+=29;Offsets.Bottom+=23;Slot->SetOffsets(Offsets);}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if(!TestTrue(TEXT("Edited transient WBP compiles"),Blueprint->Status!=BS_Error))return false;
	const auto* SourceDefaults=Source->GeneratedClass->GetDefaultObject();
	auto* EditedDefaults=Blueprint->GeneratedClass->GetDefaultObject();
	for(TFieldIterator<FProperty> Property(Source->ParentClass);Property;++Property)
		if(Property->HasAnyPropertyFlags(CPF_Edit) && !Property->HasAnyPropertyFlags(CPF_Transient|CPF_InstancedReference|CPF_ContainsInstancedReference))
			Property->CopyCompleteValue_InContainer(EditedDefaults,SourceDefaults);
	// Class-default edits made after compilation must refresh Unreal's optimized instance defaults.
	CastChecked<UWidgetBlueprintGeneratedClass>(Blueprint->GeneratedClass)->UpdateCustomPropertyListForPostConstruction();
	FWorldContext* Context=nullptr;auto* World=PDTestWorldUtils::CreateTestWorld(Context);
	ON_SCOPE_EXIT {PDTestWorldUtils::DestroyTestWorld(World);};
	auto* Controller=World->SpawnActor<APlayerController>();World->AddController(Controller);
	auto* Local=NewObject<ULocalPlayer>(GEngine);Local->PlayerController=Controller;Controller->Player=Local;Controller->SetAsLocalPlayerController();
	Controller->PlayerState=World->SpawnActor<APlayerState>();
	auto* SourceMap=LoadObject<UPDMapData>(nullptr,TEXT("/Game/PADO/UI/Map/DA_Map_RuinedCity.DA_Map_RuinedCity"));
	if(!TestNotNull(TEXT("Existing calibrated map"),SourceMap))return false;
	TStrongObjectPtr<UPDMapData> FixtureMap(DuplicateObject<UPDMapData>(SourceMap,GetTransientPackage()));auto* Map=FixtureMap.Get();Map->Level=World;
	auto* Settings=GetMutableDefault<UPDUISettings>();Settings->Maps.Add(Map);ON_SCOPE_EXIT {Settings->Maps.Remove(Map);};
	TStrongObjectPtr<UDataTable> Quests(NewObject<UDataTable>());Quests->RowStruct=FPDServiceQuestData::StaticStruct();
	FPDServiceQuestData Quest;Quest.TitleKey=TEXT("Quest.Quest_FirstAmmo.Title");Quest.NpcId=TEXT("StyleNPC");
	FPDQuestObjective Goal;Goal.Id=TEXT("StyleGoal");Goal.Count=3;Goal.Description=FText::FromString(TEXT("Designer template"));Quest.Objectives.Add(Goal);Quests->AddRow(TEXT("Style"),Quest);
	auto* Service=NewObject<UPDServiceComponent>(Controller);Controller->AddInstanceComponent(Service);Service->RegisterComponent();
	*FindFProperty<FSoftObjectProperty>(Service->GetClass(),TEXT("ServiceQuests"))->ContainerPtrToValuePtr<TSoftObjectPtr<UDataTable>>(Service)=Quests.Get();
	auto* Runtime=FindFProperty<FStructProperty>(Service->GetClass(),TEXT("RuntimeState"))->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service);Runtime->AcceptedQuests={TEXT("Style")};Runtime->Revision=1;
	FVector2D ExitWorld;
	if(!TestTrue(TEXT("Fixture point projects through the real map calibration"),Map->ImageToWorld(FVector2D(Map->ImageSize)*FVector2D(.72,.58),ExitWorld)))return false;
	auto* Exit=World->SpawnActor<APDRaidExtractionPoint>(FVector(ExitWorld,0),FRotator::ZeroRotator);Exit->ExitId=TEXT("STYLE_EXIT");
	TStrongObjectPtr<UPDMapScreenWidget> Screen(CreateWidget<UPDMapScreenWidget>(Controller,Blueprint->GeneratedClass.Get()));
	const auto Slate=Screen->TakeWidget();
	if(!TestNotNull(TEXT("WBP selects shared style"),Screen->GetMapStyle()))return false;
	TStrongObjectPtr<UPDMapStyle> Visuals(DuplicateObject<UPDMapStyle>(Screen->MapStyle.Get(),GetTransientPackage()));Screen->MapStyle=Visuals.Get();
	TestTrue(TEXT("Runtime selects the registered fixture map"),Screen->GetMap()==Map);Screen->ShowEntireMap();
	TestEqual(TEXT("Runtime preserves designer font size, including fractional sizes"),float(CastChecked<UTextBlock>(Screen->GetWidgetFromName(TEXT("Text_North")))->GetFont().Size),29.5f);
	TestTrue(TEXT("Runtime preserves designer badge brush"),CastChecked<UBorder>(Screen->GetWidgetFromName(TEXT("NorthBadge")))->Background.TintColor.GetSpecifiedColor()==FLinearColor(1,0,1,1));
	if(!TestEqual(TEXT("Live quest source creates a designer-styled row"),Screen->QuestList->GetChildrenCount(),1))return false;
	TestTrue(TEXT("Generated quest rows preserve designer padding"),CastChecked<UBorder>(Screen->QuestList->GetChildAt(0))->GetPadding()==EditedPadding);
	auto* Legend=Cast<UPDMapStylePreviewWidget>(Screen->GetWidgetFromName(TEXT("LegendStyle_Exit")));
	if(!TestNotNull(TEXT("Legend uses the shared designer preview control"),Legend))return false;
	TestTrue(TEXT("Legend and world renderer resolve the identical role data"),Legend->GetMarkerStyle()==&Visuals->Extraction);
	Screen->LegendPanel->SetVisibility(ESlateVisibility::Visible);
	auto& Marker=Visuals->Extraction;Marker.Brush=BadgeBrush;Marker.Brush.ImageSize=FVector2D(64,42);Marker.Brush.TintColor=FLinearColor(0,1,1,1);Marker.RotationDegrees=0;Marker.BorderBrush.DrawAs=ESlateBrushDrawType::NoDrawType;
	Marker.Label.bVisible=true;Marker.Label.Color=FLinearColor(0,1,0,1);Marker.Label.ShadowColor=FLinearColor::Transparent;Marker.Label.Font.Size=31.5f;
	Marker.Label.Anchor=FVector2D(.5,.5);Marker.Label.Alignment=FVector2D::ZeroVector;Marker.Label.Offset=FVector2D(50,0);
	FString Folder;FParse::Value(FCommandLine::Get(),TEXT("PDMapStyleCaptures="),Folder);
	if(Folder.IsEmpty())Folder=FPaths::ProjectSavedDir()/TEXT("Automation/MapStyle");IFileManager::Get().MakeDirectory(*Folder,true);
	const auto Capture=[&](FVector2D DrawSize,const TCHAR* Name)
	{
		FWidgetRenderer Renderer(false);auto* Target=Renderer.DrawWidget(Slate,DrawSize);
		if(!Target){AddError(TEXT("Map style render target unavailable"));return;}
		for(int32 Pass=0;Pass<3;++Pass)Renderer.DrawWidget(Target,Slate,DrawSize,0.f);
		FlushRenderingCommands();TArray<FColor> Pixels;FReadSurfaceDataFlags Flags(RCM_UNorm);Flags.SetLinearToGamma(false);
		if(!TestTrue(TEXT("Actual runtime pixels are readable"),Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags)))return;
		FVector2D ImagePoint;Map->WorldToImage(ExitWorld,ImagePoint);const FVector2D Center=Screen->ImageToLocal(ImagePoint);
		const float Scale=Screen->GetDesignScale(FGeometry::MakeRoot(DrawSize,FSlateLayoutTransform()));
		const int32 Width=FMath::RoundToInt(DrawSize.X),Height=FMath::RoundToInt(DrawSize.Y);
		const auto AreaGeometry=Screen->BodySwitcher->GetCachedGeometry();
		const auto AreaOrigin=Screen->GetCachedGeometry().AbsoluteToLocal(AreaGeometry.GetAbsolutePosition());
		const auto AreaSize=AreaGeometry.GetAbsoluteSize()/Screen->GetCachedGeometry().GetAccumulatedLayoutTransform().GetScale();
		TestTrue(FString::Printf(TEXT("Edited WBP map bounds drive rendering and hit testing at %.0fx%.0f: actual %s / %s, authored %s / %s"),DrawSize.X,DrawSize.Y,*Screen->Viewport->ViewOrigin.ToString(),*Screen->Viewport->ViewSize.ToString(),*AreaOrigin.ToString(),*AreaSize.ToString()),Screen->Viewport->ViewOrigin.Equals(AreaOrigin,1.) && Screen->Viewport->ViewSize.Equals(AreaSize,1.));
		const FVector2D Extent=FVector2D(Marker.Brush.ImageSize)*Scale;
		FIntRect Cyan(Width,Height,0,0);
		for(int32 Y=FMath::Max(0,FMath::FloorToInt(Center.Y-Extent.Y));Y<FMath::Min(Height,FMath::CeilToInt(Center.Y+Extent.Y));++Y)
			for(int32 X=FMath::Max(0,FMath::FloorToInt(Center.X-Extent.X));X<FMath::Min(Width,FMath::CeilToInt(Center.X+Extent.X));++X)
			{const auto P=Pixels[Y*Width+X];if(P.R<10&&P.G>245&&P.B>245){Cyan.Min.X=FMath::Min(Cyan.Min.X,X);Cyan.Min.Y=FMath::Min(Cyan.Min.Y,Y);Cyan.Max.X=FMath::Max(Cyan.Max.X,X+1);Cyan.Max.Y=FMath::Max(Cyan.Max.Y,Y+1);}}
		TestTrue(TEXT("Style-edited marker width reaches actual pixels"),FMath::IsNearlyEqual(float(Cyan.Width()),float(Extent.X),3.f));
		TestTrue(TEXT("Style-edited marker height reaches actual pixels"),FMath::IsNearlyEqual(float(Cyan.Height()),float(Extent.Y),3.f));
		auto RenderFont=Marker.Label.Font;RenderFont.Size*=Scale;
		const FVector2D TextSize=FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(FText::FromName(Exit->ExitId),RenderFont);
		const FVector2D TextStart=Center+Marker.Label.Offset*Scale;
		FIntRect Green(Width,Height,0,0);
		for(int32 Y=FMath::Max(0,FMath::FloorToInt(TextStart.Y));Y<FMath::Min(Height,FMath::CeilToInt(TextStart.Y+TextSize.Y+2));++Y)
			for(int32 X=FMath::Max(0,FMath::FloorToInt(TextStart.X));X<FMath::Min(Width,FMath::CeilToInt(TextStart.X+TextSize.X+2));++X)
			{const auto Pixel=Pixels[Y*Width+X];if(Pixel.R<30&&Pixel.G>200&&Pixel.B<30){Green.Min.X=FMath::Min(Green.Min.X,X);Green.Max.X=FMath::Max(Green.Max.X,X+1);}}
		TestTrue(TEXT("Style label font and color reach actual pixels"),Green.Width()>TextSize.X*.75 && Green.Width()<=TextSize.X+3);
		const auto BadgeGeometry=Screen->GetWidgetFromName(TEXT("NorthBadge"))->GetCachedGeometry();
		const FVector2D Sample=Screen->GetCachedGeometry().AbsoluteToLocal(BadgeGeometry.LocalToAbsolute(FVector2D(3,3)));
		const int32 Index=FMath::Clamp(FMath::RoundToInt(Sample.Y),0,Height-1)*Width+FMath::Clamp(FMath::RoundToInt(Sample.X),0,Width-1);
		const auto P=Pixels[Index];TestTrue(TEXT("WBP designer color reaches actual runtime pixels"),P.R>245&&P.G<10&&P.B>245);
		const auto LegendGeometry=Legend->GetCachedGeometry();
		const auto LegendCenter=Screen->GetCachedGeometry().AbsoluteToLocal(LegendGeometry.LocalToAbsolute(LegendGeometry.GetLocalSize()*.5));
		const auto LegendPixel=Pixels[FMath::Clamp(FMath::RoundToInt(LegendCenter.Y),0,Height-1)*Width+FMath::Clamp(FMath::RoundToInt(LegendCenter.X),0,Width-1)];
		TestTrue(TEXT("Legend uses the same edited marker color in actual pixels"),LegendPixel.R<10&&LegendPixel.G>245&&LegendPixel.B>245);
		FBufferArchive Bytes;TestTrue(TEXT("Designer/runtime comparison saved"),FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes)&&FFileHelper::SaveArrayToFile(Bytes,*(Folder/Name)));
	};
	if(FApp::CanEverRender())
	{
		Capture({1280,720},TEXT("DesignerToRuntime-1280.png"));Capture({1920,1080},TEXT("DesignerToRuntime-1920.png"));
		Capture({2560,1080},TEXT("DesignerToRuntime-Ultrawide.png"));
		Marker.Brush.ImageSize=FVector2D(96,58);Marker.Label.Font.Size=44.f;
		TestTrue(TEXT("Live style edits also reach the legend without rebuilding the screen"),Legend->GetMarkerStyle()->Brush.ImageSize.Equals(FVector2D(96,58)));
		Capture({1920,1080},TEXT("LiveStyleEdit-1920.png"));
	}
	Screen->CenterOnPlayer();Screen->ShowEntireMap();Screen->ToggleLegend();Screen->ToggleLegend();
	TestTrue(TEXT("Map interactions preserve edited style data"),Marker.Brush.ImageSize.Equals(FVector2D(96,58))||!FApp::CanEverRender());
	TestTrue(TEXT("Original designer blueprint was never edited"),CastChecked<UTextBlock>(Source->WidgetTree->FindWidget(TEXT("Text_North")))->GetFont().Size!=29.5f);
	return true;
}
#endif
