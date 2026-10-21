#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Character/PDPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "NPC/Service/PDServiceComponent.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/Save/PDSaveStatusWidget.h"
#include "UI/Save/ViewModel/PDSaveStatusViewModel.h"

/** NPC 거래의 파일 저장 상태: 서버 → 소유자 전달, 최근 요청 기준 표시, NPC 창 저장 줄과 화면 구석 표시(UI 문서 §4). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceSaveStateTest, "PADO.UI.Service.SaveState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDServiceSaveStateTest::RunTest(const FString&)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	UPDServiceViewModel* ViewModel = nullptr;
	UPDSaveStatusViewModel* Corner = nullptr;
	ON_SCOPE_EXIT
	{
		for (UPDViewModelBase* Model : TArray<UPDViewModelBase*>{ViewModel, Corner})
		{
			if (Model)
			{
				Model->DeinitializeViewModel();
				Model->RemoveFromRoot();
			}
		}
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		Instance->RemoveFromRoot();
	};
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	FString Error;
	ULocalPlayer* Player = Instance->CreateLocalPlayer(0, Error, false);
	if (!TestNotNull(TEXT("Local player"), Player)) return false;
	Player->ViewportClient = nullptr;
	World->InitializeActorsForPlay(FURL());
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	Controller->Player = Player;
	Player->PlayerController = Controller;
	Controller->SetAsLocalPlayerController();
	UPDServiceComponent* Service = Controller->FindComponentByClass<UPDServiceComponent>();
	UPDServiceRequestSubsystem* Requests = Player->GetSubsystem<UPDServiceRequestSubsystem>();
	if (!TestNotNull(TEXT("Service component"), Service) || !TestNotNull(TEXT("Request subsystem"), Requests)) return false;
	ViewModel = NewObject<UPDServiceViewModel>();
	ViewModel->AddToRoot();
	ViewModel->InitializeViewModel(Player);
	Corner = NewObject<UPDSaveStatusViewModel>();
	Corner->AddToRoot();
	Corner->InitializeViewModel(Player);
	auto Line = [](const TCHAR* Key) { return FText::Format(UPDServiceViewModel::Text(TEXT("Save.Line")), UPDServiceViewModel::Text(Key)).ToString(); };
	auto State = [Requests] { return Requests->GetLatestSave().State; };

	// 코어가 저장을 연결하기 전(세션 전용)에는 저장 상태를 보이지 않는다.
	TestFalse(TEXT("Session-only trades have no save state"), Requests->HasSaveState());
	TestTrue(TEXT("No save line before core connects"), ViewModel->SaveText.IsEmpty());
	TestEqual(TEXT("Corner stays hidden"), Corner->GetStatus(), EPDSaveStatus::Hidden);

	// 접수: 서버 기록과 소유자 표시 모두 "저장 대기".
	if (!TestTrue(TEXT("Fake core restores and subscribes"), Service->SetDebugFakeCore(true))) return false;
	FPDServiceCheckpointReceipt Receipt;
	Receipt.Context = Service->GetPersistenceContext();
	Receipt.NpcRequestId = 5;
	Receipt.NpcRevision = Service->GetRuntimeState().Revision;
	Receipt.ResultId = FGuid::NewGuid();
	TestTrue(TEXT("Receipt accepted"), Service->NotifyCheckpointAccepted(Receipt));
	TestEqual(TEXT("Owner got the receipt"), Requests->GetLatestSave().Receipt.NpcRequestId, static_cast<int64>(5));
	TestTrue(TEXT("Accepted is not saved"), State() == EPDServiceFileSaveState::NotScheduled);
	TestEqual(TEXT("NPC window shows waiting"), ViewModel->SaveText.ToString(), Line(TEXT("Save.NotScheduled")));
	TestEqual(TEXT("Corner shows waiting"), Corner->GetStatus(), EPDSaveStatus::Waiting);

	TestTrue(TEXT("Attempt pending"), Service->SendDebugFileSaveState(EPDServiceFileSaveState::Pending));
	TestEqual(TEXT("NPC window shows saving"), ViewModel->SaveText.ToString(), Line(TEXT("Save.Pending")));
	TestEqual(TEXT("Corner shows saving"), Corner->GetStatus(), EPDSaveStatus::Saving);

	// 실패: 진단 문구는 서버에만 남고, 저장 다시 시도는 거래 다시 보내기와 따로 보인다.
	TestTrue(TEXT("Attempt failed"), Service->SendDebugFileSaveState(EPDServiceFileSaveState::Failed));
	TestTrue(TEXT("Owner sees the failure"), State() == EPDServiceFileSaveState::Failed
		&& Requests->GetLatestSave().Failure == EPDServiceFileSaveFailure::WriteFailed);
	TestTrue(TEXT("Diagnostic error is not sent to the owner"), Requests->GetLatestSave().Error.IsEmpty() && !Service->FindSaveNotification(5)->Error.IsEmpty());
	TestEqual(TEXT("NPC window shows the failure"), ViewModel->SaveText.ToString(), Line(TEXT("Save.Failed")));
	TestTrue(TEXT("Save retry offered"), ViewModel->bCanRetrySave);
	TestFalse(TEXT("Trade resend is a different button"), ViewModel->bCanRetry);
	TestEqual(TEXT("Corner shows the failure"), Corner->GetStatus(), EPDSaveStatus::Failed);
	TestTrue(TEXT("Esc menu retry is offered too"), Corner->CanRetrySave());
	TestFalse(TEXT("Retry without a loaded profile is not sent"), ViewModel->RetrySave());
	TestTrue(TEXT("Failure stays retryable"), ViewModel->bCanRetrySave);

	// 앞선 요청의 알림은 최근 거래의 저장 표시를 바꾸지 않는다.
	FPDServiceSaveNotification Older = Requests->GetLatestSave();
	Older.Receipt.NpcRequestId = 3;
	Older.State = EPDServiceFileSaveState::Saved;
	TestFalse(TEXT("Older request ignored"), Requests->NotifySaveState(Older));
	TestTrue(TEXT("Failure still shown"), State() == EPDServiceFileSaveState::Failed);

	// 재시도는 새 시도 번호로 시작해 저장 완료로 끝난다.
	TestTrue(TEXT("Retry attempt pending"), Service->SendDebugFileSaveState(EPDServiceFileSaveState::Pending));
	TestTrue(TEXT("Retry attempt saved"), Service->SendDebugFileSaveState(EPDServiceFileSaveState::Saved));
	TestEqual(TEXT("NPC window shows saved"), ViewModel->SaveText.ToString(), Line(TEXT("Save.Saved")));
	TestFalse(TEXT("No retry after saving"), ViewModel->bCanRetrySave);
	TestEqual(TEXT("Corner shows saved briefly"), Corner->GetStatus(), EPDSaveStatus::Saved);

	// 새 거래는 다시 저장 대기로 시작한다.
	Receipt.NpcRequestId = 6;
	Receipt.ResultId = FGuid::NewGuid();
	TestTrue(TEXT("Newer receipt accepted"), Service->NotifyCheckpointAccepted(Receipt));
	TestEqual(TEXT("Newer trade waits again"), ViewModel->SaveText.ToString(), Line(TEXT("Save.NotScheduled")));

	// 다른 세션·프로필의 알림은 요청 번호가 작아도 새로 시작한다.
	FPDServiceSaveNotification OtherSession;
	OtherSession.Receipt.Context.SessionId = FGuid::NewGuid();
	OtherSession.Receipt.Context.ProfileId = FGuid::NewGuid();
	OtherSession.Receipt.NpcRequestId = 1;
	OtherSession.SaveRequestId = 1;
	OtherSession.State = EPDServiceFileSaveState::Pending;
	TestTrue(TEXT("Another session starts over"), Requests->NotifySaveState(OtherSession));
	TestEqual(TEXT("Its request is shown"), Requests->GetLatestSave().Receipt.NpcRequestId, static_cast<int64>(1));

	// 화면 구석 표시 합치기 규칙.
	using VM = UPDSaveStatusViewModel;
	TestEqual(TEXT("Profile retry wins over a trade failure"), VM::MergeServiceSave(EPDSaveStatus::Retrying, true, EPDServiceFileSaveState::Failed, 0.0), EPDSaveStatus::Retrying);
	TestEqual(TEXT("Trade failure wins over profile saving"), VM::MergeServiceSave(EPDSaveStatus::Saving, true, EPDServiceFileSaveState::Failed, 0.0), EPDSaveStatus::Failed);
	TestEqual(TEXT("Profile failure stays when the trade saved"), VM::MergeServiceSave(EPDSaveStatus::Failed, true, EPDServiceFileSaveState::Saved, 0.5), EPDSaveStatus::Failed);
	TestEqual(TEXT("Trade saving wins over waiting"), VM::MergeServiceSave(EPDSaveStatus::Hidden, true, EPDServiceFileSaveState::Pending, 0.0), EPDSaveStatus::Saving);
	TestEqual(TEXT("Trade saved hides after the display time"), VM::MergeServiceSave(EPDSaveStatus::Hidden, true, EPDServiceFileSaveState::Saved, VM::SavedDisplaySeconds + 0.1), EPDSaveStatus::Hidden);
	TestEqual(TEXT("No trade state keeps the profile status"), VM::MergeServiceSave(EPDSaveStatus::Saving, false, EPDServiceFileSaveState::Failed, 0.0), EPDSaveStatus::Saving);
	TestFalse(TEXT("Waiting has corner text"), UPDSaveStatusWidget::GetStatusText(EPDSaveStatus::Waiting, false).IsEmpty());

	const FStringTableConstPtr Table = FStringTableRegistry::Get().FindStringTable(TEXT("/Game/PADO/UI/Localization/ST_Service.ST_Service"));
	for (const TCHAR* Key : {TEXT("Save.NotScheduled"), TEXT("Save.Line"), TEXT("Button.SaveRetry")})
	{
		FString Source;
		TestTrue(*FString::Printf(TEXT("%s has text"), Key), Table.IsValid() && Table->GetSourceString(Key, Source) && !Source.IsEmpty());
	}
	TestTrue(TEXT("Fake core unsubscribes"), Service->SetDebugFakeCore(false));
	return true;
}
#endif
