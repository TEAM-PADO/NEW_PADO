#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/PDUIAudioTuning.h"
#include "UI/PDUISettings.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "Serialization/ObjectWriter.h"
#include "Serialization/ObjectReader.h"
#include <limits>
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "AudioDeviceHandle.h"
#include "AudioDeviceManager.h"
#include "GameFramework/PlayerController.h"
#include "Components/AudioComponent.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "HAL/FileManager.h"
#include "PackageTools.h"
#include "UObject/StrongObjectPtr.h"
#include "Slate/WidgetRenderer.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Serialization/BufferArchive.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIAudioTuningLevelsTest,"PADO.UI.AudioTuning.AssetValues",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDUIAudioTuningLevelsTest::RunTest(const FString&)
{
	auto* Wave=NewObject<USoundWaveProcedural>();
	TestTrue(TEXT("Native asset accepts tuning"),PDUIAudioTuning::SetLevels(*Wave,.37f,1.42f));
	TestEqual(TEXT("Gain is stored on the native wave parsed by game audio"),Wave->Volume,.37f);
	TestEqual(TEXT("Pitch is stored on the native wave parsed by game audio"),Wave->Pitch,1.42f);
	TArray<uint8> Bytes;FObjectWriter Writer(Wave,Bytes);
	auto* Reloaded=NewObject<USoundWaveProcedural>();FObjectReader Reader(Reloaded,Bytes);
	TestEqual(TEXT("Gain survives asset serialization"),Reloaded->Volume,.37f);
	TestEqual(TEXT("Pitch survives asset serialization"),Reloaded->Pitch,1.42f);
	PDUIAudioTuning::SetLevels(*Wave,-2,100);
	TestEqual(TEXT("Negative gain cannot corrupt the asset"),Wave->Volume,0.f);
	TestEqual(TEXT("Pitch respects engine range"),Wave->Pitch,4.f);
	TestFalse(TEXT("Non-finite edits are rejected"),PDUIAudioTuning::SetLevels(*Wave,std::numeric_limits<float>::infinity(),1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIAudioTuningSourcesTest,"PADO.UI.AudioTuning.ExistingSources",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDUIAudioTuningSourcesTest::RunTest(const FString&)
{
	const auto Waves=PDUIAudioTuning::CollectWaves();
	TestTrue(TEXT("UI library is available"),Waves.Num()>0);
	TSet<USoundWave*> Unique;
	for(auto* Wave:Waves){TestFalse(TEXT("Aliased events do not create duplicate controls"),Unique.Contains(Wave));Unique.Add(Wave);}
	for(const auto& Pair:GetDefault<UPDUISettings>()->FeedbackSounds)
		if(auto* Wave=Cast<USoundWave>(Pair.Value.LoadSynchronous()))TestTrue(TEXT("Existing feedback mapping reuses the same object"),Unique.Contains(Wave));
	TestFalse(TEXT("Unused Free_UI candidates are not imported"),Waves.ContainsByPredicate([](const USoundWave* Wave){return Wave->GetPathName().StartsWith(TEXT("/Game/Free_UI/"));}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIAudioTuningDiskTest,"PADO.UI.AudioTuning.SaveReload",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDUIAudioTuningDiskTest::RunTest(const FString&)
{
	const auto Sources=PDUIAudioTuning::CollectWaves();if(!TestTrue(TEXT("Source wave exists"),Sources.Num()>0))return false;
	TStrongObjectPtr<USoundWave> Source(Sources[0]);const float SourceVolume=Source->Volume,SourcePitch=Source->Pitch;
	const FString Suffix=FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Mount=TEXT("/PADOAudioTuningTest")+Suffix+TEXT("/");
	const FString Directory=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Automation/UIAudioTuning")/Suffix)+TEXT("/");
	IFileManager::Get().MakeDirectory(*Directory,true);FPackageName::RegisterMountPoint(Mount,Directory);
	const FString PackageName=Mount+TEXT("Probe"),Filename=Directory+TEXT("Probe.uasset");
	ON_SCOPE_EXIT {FPackageName::UnRegisterMountPoint(Mount,Directory);IFileManager::Get().Delete(*Filename);};
	auto* Package=CreatePackage(*PackageName);
	auto* Copy=DuplicateObject<USoundWave>(Source.Get(),Package,TEXT("Probe"));Copy->SetFlags(RF_Public|RF_Standalone);
	PDUIAudioTuning::SetLevels(*Copy,.47f,1.32f);
	if(!TestTrue(TEXT("Panel save path writes the sound package"),PDUIAudioTuning::SaveWaves({Copy})))return false;
	TestTrue(TEXT("Sound package exists on disk"),IFileManager::Get().FileExists(*Filename));
	Copy=nullptr;
	if(!TestTrue(TEXT("Probe can be unloaded before verifying"),UPackageTools::UnloadPackages({Package})))return false;
	Package=nullptr;
	auto* Reloaded=LoadObject<USoundWave>(nullptr,*(PackageName+TEXT(".Probe")));
	if(TestNotNull(TEXT("Saved wave loads afresh"),Reloaded))
	{
		TestEqual(TEXT("Disk reload retains native gain"),Reloaded->Volume,.47f);
		TestEqual(TEXT("Disk reload retains native pitch"),Reloaded->Pitch,1.32f);
		UPackage* ReloadedPackage=Reloaded->GetPackage();Reloaded=nullptr;UPackageTools::UnloadPackages({ReloadedPackage});
	}
	TestEqual(TEXT("Original game wave gain remains unchanged"),Source->Volume,SourceVolume);
	TestEqual(TEXT("Original game wave pitch remains unchanged"),Source->Pitch,SourcePitch);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIAudioTuningPreviewTest,"PADO.UI.AudioTuning.PIEPreview",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDUIAudioTuningPreviewTest::RunTest(const FString&)
{
	UWorld* World=UWorld::CreateWorld(EWorldType::PIE,false,TEXT("AudioTuningPreviewTest"));
	GEngine->CreateNewWorldContext(EWorldType::PIE).SetCurrentWorld(World);
	if(auto* Manager=FAudioDeviceManager::Get())
	{
		auto Params=Manager->GetDefaultParamsForNewWorld();Params.AssociatedWorld=World;
		World->SetAudioDevice(Manager->RequestAudioDevice(Params));
	}
	ON_SCOPE_EXIT {GEngine->DestroyWorldContext(World);World->DestroyWorld(false);};
	auto* Controller=World->SpawnActor<APlayerController>();Controller->SetAsLocalPlayerController();
	// This minimal world does not run actor initialization; normal PIE registers
	// controllers during PostInitializeComponents before a UI can request audio.
	World->AddController(Controller);
	TestTrue(TEXT("Preview chooses a local PIE world"),PDUIAudioTuning::FindPreviewWorld()==World);
	const auto Waves=PDUIAudioTuning::CollectWaves();if(Waves.IsEmpty())return false;
	if(!World->GetAudioDevice().IsValid()){AddWarning(TEXT("Audio device unavailable: audible playback not verified."));return true;}
	auto* Component=PDUIAudioTuning::PlayPreview(*Waves[0]);
	if(TestNotNull(TEXT("PIE audition creates an audio component"),Component))
	{
		TestTrue(TEXT("Preview uses the real game world audio path"),Component->GetWorld()==World);
		TestTrue(TEXT("Preview reuses the exact runtime sound wave"),Component->GetSound()==Waves[0]);
		TestTrue(TEXT("Preview is a UI sound"),Component->bIsUISound);
		Component->Stop();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDUIAudioTuningPanelTest,"PADO.UI.AudioTuning.Panel",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDUIAudioTuningPanelTest::RunTest(const FString&)
{
	if(!FApp::CanEverRender()){AddWarning(TEXT("Panel render requires RHI."));return true;}
	TArray<UPackage*> DirtyBefore;for(auto* Wave:PDUIAudioTuning::CollectWaves())if(Wave->GetPackage()->IsDirty())DirtyBefore.Add(Wave->GetPackage());
	const auto Panel=PDUIAudioTuning::CreatePanel();
	FWidgetRenderer Renderer(false);UTextureRenderTarget2D* Target=nullptr;
	for(int32 Pass=0;Pass<3;++Pass)Target=Renderer.DrawWidget(Panel,FVector2D(1100,760));
	if(TestNotNull(TEXT("Actual tuning panel renders"),Target))
	{
		FBufferArchive Bytes;FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes);
		const FString Directory=FPaths::ProjectSavedDir()/TEXT("Automation/UIAudioTuning");IFileManager::Get().MakeDirectory(*Directory,true);
		TestTrue(TEXT("Panel capture saves"),FFileHelper::SaveArrayToFile(Bytes,*(Directory/TEXT("Panel.png"))));
	}
	for(auto* Wave:PDUIAudioTuning::CollectWaves())TestTrue(TEXT("Opening/rendering the panel never dirties an untouched sound"),!Wave->GetPackage()->IsDirty() || DirtyBefore.Contains(Wave->GetPackage()));
	return true;
}
#endif
