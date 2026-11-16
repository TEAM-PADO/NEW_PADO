#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Slate/SceneViewport.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/PDUISubsystem.h"
#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"
#include "UI/Save/PDSaveStatusWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Slate/WidgetRenderer.h"
#include "ImageUtils.h"
#include "Serialization/BufferArchive.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "RenderingThread.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SViewport.h"

namespace PDServiceProfileSaveTests
{
UE_DEFINE_GAMEPLAY_TAG_STATIC(Material, "Item.Id.Test.UIProfileSaveMaterial");

/** 실제 로컬 프로필 API와 GUID 파일을 사용합니다. 서버 알림을 흉내 내 저장 완료로 만들지 않습니다. */
class FRun final : public IAutomationLatentCommand
{
public:
	explicit FRun(FAutomationTestBase* InTest) : Test(InTest)
	{
		Instance = NewObject<UGameInstance>(GEngine);
		Instance->AddToRoot();
		Instance->InitializeStandalone();
		World = Instance->GetWorld();
		Viewport = NewObject<UGameViewportClient>(GEngine);
		Instance->GetWorldContext()->GameViewport = Viewport;
		Viewport->Init(*Instance->GetWorldContext(), Instance, false);
		// 창 없는 뷰포트라도 실제 FViewport를 둬 다음 엔진 틱의 플레이어 자동 제거를 피합니다.
		SceneViewport = MakeShared<FSceneViewport>(Viewport, SNew(SViewport));
		Viewport->Viewport = SceneViewport.Get();
		FString Error;
		Player = Instance->CreateLocalPlayer(0, Error, false);
		auto* Controller = World->SpawnActor<APlayerController>();
		Controller->Player = Player;
		Player->PlayerController = Controller;
		World->InitializeActorsForPlay(FURL());
		Profile = Instance->GetSubsystem<UPDProfileSubsystem>();
		Requests = Player->GetSubsystem<UPDServiceRequestSubsystem>();
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>(Validator.Get());
		UPDItemDefinition* Definition = NewObject<UPDItemDefinition>(Catalog);
		Definition->ItemId = Material;
		Definition->MaxStackSize = 20;
		Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
		Catalog->Initialize({Definition}, Error);
		Validator->SetCatalogOverride(Catalog);
		UPDProfileSubsystem::MakeSlotName(Owner, Slot, File);
	}
	~FRun()
	{
		CloseWindow();
		CornerWidget.Reset();
		Instance->Shutdown();
		Viewport->Viewport = nullptr;
		SceneViewport.Reset();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	}
	bool Update() override
	{
		if (FPlatformTime::Seconds() - Started > 35.)
		{
			Test->AddError(TEXT("Local profile UI save test timed out"));
			return true;
		}
		FString Error;
		if (Stage == 0)
		{
			if (!Test->TestTrue(TEXT("Isolated profile"), Profile->CreateProfile(Owner, Slot, Error))) return true;
			Checkpoint.SessionId = FGuid::NewGuid();
			Checkpoint.ProfileId = Profile->GetProfile().ProfileId;
			Profile->BindSession(Checkpoint.SessionId, Error);
			// 이전 요청 번호가 크더라도 새 문맥의 높은 NPC 개정이 최신입니다.
			AddReceipt(50, 1);
			AddReceipt(1, 2);
			Test->TestTrue(TEXT("Receipt API before window opens"), Profile->SynchronizeNPCReceipts(Checkpoint.SessionId, Checkpoint.NPCReceipts));
			FPDItemContainerEntry Entry;
			Entry.SlotIndex = 0;
			Entry.Item = FPDItemInstance::MakeNew(Material, 4);
			Checkpoint.Items.Inventory.Add(Entry);
			Entry.Item = FPDItemInstance::MakeNew(Material, 3);
			Checkpoint.Items.Stash.Add(Entry);
			Commit(2, Error);
			OpenWindow();
			Corner = Player->GetSubsystem<UPDUISubsystem>()->FindOrCreateViewModel<UPDSaveStatusViewModel>();
			Test->TestEqual(TEXT("Latest revision beats request number"), Requests->GetLatestSave().Receipt.NpcRequestId, int64(1));
			CheckLine(TEXT("Save.NotScheduled"));
			Test->TestEqual(TEXT("Accepted progress waits without a file write"), Corner->GetStatus(), EPDSaveStatus::Waiting);
			Test->TestTrue(TEXT("Waiting is unsaved progress"), Corner->IsSaveAtRisk());
			Test->TestFalse(TEXT("Receipt alone does not schedule saving"), Profile->IsBusy());
			CaptureCorner(TEXT("Waiting"), EPDSaveStatus::Waiting);
			CloseWindow();
			Profile->SetDebugSaveFailures(1);
			FirstAttempt = Profile->RequestSave(Error, true);
			Test->TestTrue(TEXT("Real file queued"), FirstAttempt > 0);
			Test->TestEqual(TEXT("Closed window still shows corner saving"), Corner->GetStatus(), EPDSaveStatus::Saving);
			CaptureCorner(TEXT("Saving"), EPDSaveStatus::Saving);
			Profile->ReleaseSessionBinding(); // 메뉴에서 Controller·서비스 전송 없이 재시도
			++Stage;
		}
		else if (Stage == 1 && Profile->IsSaveRetryPending())
		{
			Test->TestEqual(TEXT("Failure automatically retries with window closed"), Corner->GetStatus(), EPDSaveStatus::Retrying);
			CaptureCorner(TEXT("Retrying"), EPDSaveStatus::Retrying);
			OpenWindow();
			CheckLine(TEXT("Save.Retrying"));
			Test->TestFalse(TEXT("Automatic retry does not offer another retry"), Model->bCanRetrySave);
			Test->TestFalse(TEXT("Save failure never enables trade resend"), Model->bCanRetry);
			++Stage;
		}
		else if (Stage == 2 && !Profile->IsBusy())
		{
			CheckLine(TEXT("Save.Saved"));
			CaptureCorner(TEXT("Saved"), EPDSaveStatus::Saved);
			CheckSnapshot(Profile->GetProfile());
			Test->TestTrue(TEXT("Retry gets a new file attempt"), Requests->GetLatestSave().SaveRequestId > FirstAttempt);
			const double ChangedAt = Requests->GetLatestSaveChangedAt();
			FPDServiceSaveNotification Stale = Requests->GetLatestSave();
			Stale.State = EPDServiceFileSaveState::Failed;
			Stale.Error = TEXT("private diagnostic");
			Profile->OnNPCFileSaveStateChanged.Broadcast(Stale);
			Requests->NotifySaveState(Stale);
			CheckLine(TEXT("Save.Saved"));
			Test->TestEqual(TEXT("Stale/duplicate notifications do not restart display timer"), Requests->GetLatestSaveChangedAt(), ChangedAt);
			Profile->BindSession(Checkpoint.SessionId, Error);
			for (auto& Receipt : Checkpoint.NPCReceipts) Receipt.Context.RestoreGenerationId = FGuid::NewGuid();
			Profile->SynchronizeNPCReceipts(Checkpoint.SessionId, Checkpoint.NPCReceipts);
			Test->TestEqual(TEXT("Map restore updates context without replaying saved banner"), Requests->GetLatestSaveChangedAt(), ChangedAt);
			CloseWindow();
			OpenWindow();
			CheckLine(TEXT("Save.Saved"));
			AddReceipt(2, 3);
			Commit(3, Error);
			Profile->SetDebugSaveFailures(1);
			Profile->RequestSave(Error, false);
			++Stage;
		}
		else if (Stage == 3 && !Profile->IsBusy())
		{
			CheckLine(TEXT("Save.Failed"));
			CaptureCorner(TEXT("Failed"), EPDSaveStatus::Failed);
			Test->TestTrue(TEXT("Existing save retry button available"), Model->bCanRetrySave);
			Profile->ReleaseSessionBinding();
			Test->TestTrue(TEXT("Existing UI retries only file save without Controller"), Model->RetrySave());
			Test->TestFalse(TEXT("No service request sent during retry"), Requests->IsBusy() || Requests->CanRetry());
			++Stage;
		}
		else if (Stage == 4 && !Profile->IsBusy())
		{
			CheckLine(TEXT("Save.Saved"));
			CheckSnapshot(Profile->GetProfile());
			Test->TestTrue(TEXT("Actual file reload"), Profile->RequestLoadProfile(Owner, Slot, Error));
			++Stage;
		}
		else if (Stage == 5 && !Profile->IsBusy())
		{
			CheckSnapshot(Profile->GetProfile());
			Test->TestEqual(TEXT("Retry did not reexecute NPC progress"), Profile->GetProfile().NPCProgress.Revision, int64(3));
			Test->TestTrue(TEXT("Loading clears runtime-only NPC receipt display"), !Requests->HasSaveState() && Model->SaveText.IsEmpty());
			FPDServiceSaveNotification Old;
			Old.Receipt = Checkpoint.NPCReceipts.Last();
			Old.State = EPDServiceFileSaveState::Failed;
			Requests->NotifySaveState(Old);
			Test->TestFalse(TEXT("Old server callback cannot repopulate reloaded profile"), Requests->HasSaveState());
			Test->TestTrue(TEXT("Delete only isolated test file"), UGameplayStatics::DeleteGameInSlot(File, 0));
			return true;
		}
		return false;
	}
private:
	void OpenWindow()
	{
		Model = NewObject<UPDServiceViewModel>();
		Model->AddToRoot();
		Model->InitializeViewModel(Player);
	}
	void CloseWindow()
	{
		if (!Model) return;
		Model->ClearStatus();
		Model->DeinitializeViewModel();
		Model->RemoveFromRoot();
		Model = nullptr;
	}
	void CaptureCorner(const TCHAR* Name, EPDSaveStatus Expected)
	{
		if (!FApp::CanEverRender()) return;
		if (!CornerWidget.IsValid())
		{
			auto* Class=LoadClass<UPDSaveStatusWidget>(nullptr,TEXT("/Game/PADO/UI/Save/WBP_SaveStatus.WBP_SaveStatus_C"));
			CornerWidget.Reset(CreateWidget<UPDSaveStatusWidget>(Instance,Class));
			if (CornerWidget.IsValid()) CornerWidget->SetPlayerContext(FLocalPlayerContext(Player));
		}
		if (!Test->TestNotNull(TEXT("Real local player's save indicator"),CornerWidget.Get())) return;
		Test->TestEqual(TEXT("Save indicator has the actual owning local player"),CornerWidget->GetOwningLocalPlayer(),Player);
		const auto Slate=CornerWidget->TakeWidget();
#if WITH_EDITOR
		// A cold editor may still be compiling UI textures after the WBP has loaded.
		FAssetCompilingManager::Get().FinishAllCompilation();
#endif
		FlushRenderingCommands();
		CornerWidget->Tick(FGeometry::MakeRoot(FVector2D(1600,900),FSlateLayoutTransform()),.016f);
		Test->TestEqual(TEXT("Rendered indicator uses the actual profile status"),Corner->GetStatus(),Expected);
		FWidgetRenderer Renderer(false);
		auto* Target=Renderer.DrawWidget(Slate,FVector2D(1600,900));
		if (!Test->TestNotNull(TEXT("Save indicator render target"),Target)) return;
		Renderer.DrawWidget(Target,Slate,FVector2D(1600,900),.016f);
		TArray<FColor> Pixels;
		Test->TestTrue(TEXT("Read real save indicator pixels"),Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels));
		const bool bVisible=Pixels.ContainsByPredicate([](const FColor& Pixel){return FMath::Max3(Pixel.R,Pixel.G,Pixel.B)>32;});
		if (bVisible!=(Expected!=EPDSaveStatus::Waiting))
		{
			CornerWidget->WidgetTree->ForEachWidget([&](UWidget* Widget)
			{
				Test->AddInfo(FString::Printf(TEXT("Save icon layout %s: visibility=%d opacity=%.2f desired=%s local=%s position=%s"),
					*Widget->GetName(),int32(Widget->GetVisibility()),Widget->GetRenderOpacity(),*Widget->GetDesiredSize().ToString(),
					*Widget->GetCachedGeometry().GetLocalSize().ToString(),*Widget->GetCachedGeometry().GetAbsolutePosition().ToString()));
			});
		}
		Test->TestEqual(TEXT("Only actual file saving/results draw corner pixels"),bVisible,Expected!=EPDSaveStatus::Waiting);
		const FString Folder=FPaths::ProjectSavedDir()/TEXT("Automation/SaveStatus");
		IFileManager::Get().MakeDirectory(*Folder,true);
		FBufferArchive Bytes;
		Test->TestTrue(TEXT("Save indicator capture exported"),FImageUtils::ExportRenderTarget2DAsPNG(Target,Bytes)
			&& FFileHelper::SaveArrayToFile(Bytes,*(Folder/FString(Name)+TEXT(".png"))));
	}
	void CheckLine(const TCHAR* Key)
	{
		const FString Expected = FText::Format(UPDServiceViewModel::Text(TEXT("Save.Line")), UPDServiceViewModel::Text(Key)).ToString();
		Test->TestEqual(Key, Model->SaveText.ToString(), Expected);
	}
	void AddReceipt(int64 Request, int64 Revision)
	{
		FPDServiceCheckpointReceipt Receipt;
		Receipt.Context = {Checkpoint.SessionId, Checkpoint.ProfileId, FGuid::NewGuid(), FGuid::NewGuid()};
		Receipt.NpcRequestId = Request;
		Receipt.NpcRevision = Revision;
		Receipt.ResultId = FGuid::NewGuid();
		Checkpoint.NPCReceipts.Add(Receipt);
	}
	void Commit(int64 Revision, FString& Error)
	{
		Checkpoint.ResultId = FGuid::NewGuid();
		Checkpoint.Sequence = Revision;
		Checkpoint.NPCProgress.Revision = Revision;
		Checkpoint.NPCProgress.Money = 90;
		Test->TestTrue(TEXT("Confirmed snapshot committed"), Profile->CommitCheckpoint(Checkpoint, Validator.Get(), Error));
	}
	void CheckSnapshot(const FPDProfileData& Data)
	{
		Test->TestEqual(TEXT("Currency is not regranted"), Data.NPCProgress.Money, int64(90));
		Test->TestTrue(TEXT("Carried reward has same quantity and instance ID"), Data.Items.Inventory.Num() == 1 && Data.Items.Inventory[0].Item == Checkpoint.Items.Inventory[0].Item);
		Test->TestTrue(TEXT("Stash reward has same quantity and instance ID"), Data.Items.Stash.Num() == 1 && Data.Items.Stash[0].Item == Checkpoint.Items.Stash[0].Item);
	}
	FAutomationTestBase* Test;
	UGameInstance* Instance = nullptr;
	UWorld* World = nullptr;
	ULocalPlayer* Player = nullptr;
	UGameViewportClient* Viewport = nullptr;
	TSharedPtr<FSceneViewport> SceneViewport;
	UPDProfileSubsystem* Profile = nullptr;
	UPDServiceRequestSubsystem* Requests = nullptr;
	UPDServiceViewModel* Model = nullptr;
	UPDSaveStatusViewModel* Corner = nullptr;
	TStrongObjectPtr<UPDSaveStatusWidget> CornerWidget;
	TStrongObjectPtr<UPDInventoryComponent> Validator{NewObject<UPDInventoryComponent>()};
	FPDProfileCheckpoint Checkpoint;
	FString Owner = TEXT("AutomationUIProfileSave"), Slot = FGuid::NewGuid().ToString(EGuidFormats::Digits), File;
	double Started = FPlatformTime::Seconds();
	int32 Stage = 0;
	int64 FirstAttempt = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceProfileSaveTest, "PADO.UI.Service.LocalProfileSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDServiceProfileSaveTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(PDServiceProfileSaveTests::FRun(this));
	return true;
}
#endif
