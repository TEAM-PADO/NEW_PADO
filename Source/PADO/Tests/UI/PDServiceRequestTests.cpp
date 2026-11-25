#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Containers/Ticker.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "Character/PDPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"

namespace
{
	struct FServiceRequestTestContext
	{
		UGameInstance* Instance = nullptr;
		UPDServiceViewModel* ViewModel = nullptr;
		UPDServiceRequestSubsystem* Requests = nullptr;
		FAutomationTestBase* Test = nullptr;
		FGameplayTag Item;
		int64 RequestId = 0;
		double StartedAt = 0;
		FTSTicker::FDelegateHandle WaitDeadline;
		TSharedRef<bool> WaitDeadlineReached = MakeShared<bool>(false);

		FString Text(const TCHAR* Key) const { return UPDServiceViewModel::Text(Key).ToString(); }
		FString Status() const { return ViewModel->StatusText.ToString(); }

		FPDServiceRequest MakeRequest(const EPDServiceType Service) const
		{
			FPDServiceRequest Request;
			Request.Service = Service;
			Request.NpcId = TEXT("NPC_Supplier");
			Request.TargetId = Item;
			Request.ViewRevision = 4;
			return Request;
		}

		FPDServiceResult Send(const EPDServiceType Service)
		{
			const FPDServiceResult Result = ViewModel->Request(MakeRequest(Service));
			RequestId = Result.RequestId;
			StartedAt = FPlatformTime::Seconds();
			FTSTicker::RemoveTicker(WaitDeadline);
			WaitDeadlineReached = MakeShared<bool>(false);
			// Use the request timer's clock. Asset loads can consume wall time before the core ticker advances.
			WaitDeadline = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Reached = WaitDeadlineReached](float)
				{
					*Reached = true;
					return false;
				}), UPDServiceRequestSubsystem::ResponseTimeout + 3.0f);
			return Result;
		}

		FPDServiceResult MakeServerResult(const EPDServiceResultCode Code) const
		{
			FPDServiceResult Result;
			Result.RequestId = RequestId;
			Result.Service = EPDServiceType::Buy;
			Result.Code = Code;
			return Result;
		}

		void Cleanup()
		{
			FTSTicker::RemoveTicker(WaitDeadline);
			UPDServiceRequestSubsystem::FakeResponse = UPDServiceRequestSubsystem::FFakeResponse();
			ViewModel->DeinitializeViewModel();
			ViewModel->RemoveFromRoot();
			UWorld* World = Instance->GetWorld();
			Instance->Shutdown();
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			Instance->RemoveFromRoot();
		}
	};
}

/** 결과(가짜 응답 또는 시간 초과)를 받아 요청이 끝나면 이어서 확인한다. 시간 초과는 5초 뒤다. */
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWaitForPDServiceIdle, TSharedPtr<FServiceRequestTestContext>, Context, TFunction<void()>, Then);
bool FWaitForPDServiceIdle::Update()
{
	// Keep a wall-clock escape only for an entirely stalled ticker; normal timeout verification uses ticker time.
	if (Context->Requests->IsBusy() && !*Context->WaitDeadlineReached && FPlatformTime::Seconds() - Context->StartedAt < 60.0) return false;
	Then();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceRequestFlowTest, "PADO.UI.Service.RequestFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDServiceRequestFlowTest::RunTest(const FString&)
{
	auto Context = MakeShared<FServiceRequestTestContext>();
	Context->Test = this;
	Context->Item = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo"), false);
	Context->Instance = NewObject<UGameInstance>(GEngine);
	Context->Instance->AddToRoot();
	Context->Instance->InitializeStandalone();
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Context->Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Context->Instance->GetWorldContext(), Context->Instance, false);
	FString Error;
	ULocalPlayer* Player = Context->Instance->CreateLocalPlayer(0, Error, false);
	// 창이 없는 시험용 뷰포트에 붙은 로컬 플레이어는 다음 틱에 엔진이 지운다. 결과를 기다리는 동안 남아 있게 뗀다.
	if (Player)
	{
		Player->ViewportClient = nullptr;
	}
	Context->Requests = Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Local player owns a service request subsystem"), Context->Requests))
	{
		return false;
	}
	Context->ViewModel = NewObject<UPDServiceViewModel>();
	Context->ViewModel->AddToRoot();
	Context->ViewModel->InitializeViewModel(Player);
	UPDServiceRequestSubsystem::FakeResponse = UPDServiceRequestSubsystem::FFakeResponse();

	// 모든 서버 거절 사유에 문구가 있다(사유 코드 이름이 키).
	Context->Text(TEXT("Reject.Format"));
	const FStringTableConstPtr Table = FStringTableRegistry::Get().FindStringTable(TEXT("/Game/PADO/UI/Localization/ST_Service.ST_Service"));
	const UEnum* Codes = StaticEnum<EPDServiceResultCode>();
	for (int32 Index = 0; Table.IsValid() && Index < Codes->NumEnums() - 1; ++Index)
	{
		const auto Code = static_cast<EPDServiceResultCode>(Codes->GetValueByIndex(Index));
		if (Code == EPDServiceResultCode::Success || Code == EPDServiceResultCode::Pending || Code == EPDServiceResultCode::Duplicate
			|| Code == EPDServiceResultCode::Busy || Code == EPDServiceResultCode::NoConnection || Code == EPDServiceResultCode::TimedOut)
		{
			continue;
		}
		FString Source;
		const FString Key = TEXT("Reject.") + Codes->GetNameStringByIndex(Index);
		TestTrue(*FString::Printf(TEXT("%s has text"), *Key), Table->GetSourceString(Key, Source) && !Source.IsEmpty());
	}
	TestTrue(TEXT("Service string table is loaded"), Table.IsValid());

	// 지급물 없는 성공은 서비스마다 무엇을 했는지 말한다(의뢰 수락을 "완료"로 보이지 않게).
	FPDServiceResult NoDelivery;
	NoDelivery.Code = EPDServiceResultCode::Success;
	NoDelivery.Service = EPDServiceType::QuestAccept;
	TestEqual(TEXT("Quest accept says accepted"), UPDServiceViewModel::DescribeResult(NoDelivery, nullptr).ToString(), Context->Text(TEXT("Done.QuestAccept")));
	NoDelivery.Service = EPDServiceType::ResearchUpgrade;
	TestEqual(TEXT("Research says the level went up"), UPDServiceViewModel::DescribeResult(NoDelivery, nullptr).ToString(), Context->Text(TEXT("Done.Research")));
	for (const TCHAR* Key : {TEXT("Done.QuestAccept"), TEXT("Done.Research")})
	{
		FString Source;
		TestTrue(*FString::Printf(TEXT("%s has text"), Key), Table.IsValid() && Table->GetSourceString(Key, Source) && !Source.IsEmpty());
	}

	// 전송 경로가 없으면 보내지 않고 바로 알린다.
	FPDServiceResult Result = Context->Send(EPDServiceType::Buy);
	TestTrue(TEXT("Missing transport is reported immediately"), Result.Code == EPDServiceResultCode::NoConnection && Result.RequestId == 0);
	TestFalse(TEXT("Missing transport does not lock the window"), Context->ViewModel->bBusy);
	TestEqual(TEXT("Missing transport is explained"), Context->Status(), Context->Text(TEXT("Client.NoConnection")));
	Result = Context->Send(EPDServiceType::None);
	TestTrue(TEXT("Invalid request is rejected before sending"), Result.Code == EPDServiceResultCode::InvalidRequest && Result.RequestId == 0);
	TestEqual(TEXT("Invalid request uses the reject format"), Context->Status(),
		FText::Format(UPDServiceViewModel::Text(TEXT("Reject.Format")), UPDServiceViewModel::Text(TEXT("Reject.InvalidRequest"))).ToString());

	// 답하지 않는 서버: 처리 중이고, 다른 요청은 받지 않는다.
	UPDServiceRequestSubsystem::FakeResponse.bEnabled = true;
	UPDServiceRequestSubsystem::FakeResponse.bSilent = true;
	Result = Context->Send(EPDServiceType::Buy);
	TestTrue(TEXT("Accepted request is pending with a request ID"), Result.Code == EPDServiceResultCode::Pending && Result.RequestId >= 1);
	TestTrue(TEXT("Pending request locks the buttons"), Context->ViewModel->bBusy);
	TestEqual(TEXT("Pending request is shown"), Context->Status(), Context->Text(TEXT("Status.Pending")));
	const FPDServiceResult Second = Context->ViewModel->Request(Context->MakeRequest(EPDServiceType::Sell));
	TestTrue(TEXT("Only one request at a time"), Second.Code == EPDServiceResultCode::Busy && Second.RequestId == 0);
	TestEqual(TEXT("Busy keeps the pending text"), Context->Status(), Context->Text(TEXT("Status.Pending")));
	FPDServiceResult Unknown = Context->MakeServerResult(EPDServiceResultCode::Success);
	Unknown.RequestId += 100;
	TestFalse(TEXT("A result for another request is ignored"), Context->Requests->NotifyResult(Unknown));

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDServiceIdle(Context, [Context]()
	{
		FAutomationTestBase* Test = Context->Test;
		UPDServiceViewModel* VM = Context->ViewModel;
		Test->TestTrue(TEXT("No answer times out"), VM->LastResult.Code == EPDServiceResultCode::TimedOut && VM->LastResult.RequestId == Context->RequestId);
		Test->TestTrue(TEXT("Timeout unlocks and offers a retry"), !VM->bBusy && VM->bCanRetry);
		Test->TestEqual(TEXT("Timeout is explained"), Context->Status(), Context->Text(TEXT("Client.TimedOut")));

		// 다시 시도는 같은 요청 번호다. 서버가 이미 처리했다면 Duplicate로 답하고, 화면은 처리 완료다.
		const FPDServiceResult Retry = VM->Retry();
		Test->TestTrue(TEXT("Retry resends the same request ID"), Retry.Code == EPDServiceResultCode::Pending && Retry.RequestId == Context->RequestId);
		Test->TestTrue(TEXT("Retry locks the buttons again"), VM->bBusy && !VM->bCanRetry);
		Test->TestTrue(TEXT("Duplicate result completes the retry"), Context->Requests->NotifyResult(Context->MakeServerResult(EPDServiceResultCode::Duplicate)));
		Test->TestEqual(TEXT("Duplicate shows the request as done"), Context->Status(), Context->Text(TEXT("Status.Done")));
		Test->TestTrue(TEXT("Completed retry cannot be retried"), !VM->bBusy && !VM->bCanRetry);

		Context->Send(EPDServiceType::Buy);
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDServiceIdle(Context, [Context]()
		{
			FAutomationTestBase* Test = Context->Test;
			UPDServiceViewModel* VM = Context->ViewModel;
			// 시간이 지난 뒤 늦게 온 결과도 받는다. 얻은 것이 간 곳과 저장 상태를 함께 보인다.
			FPDServiceResult Late = Context->MakeServerResult(EPDServiceResultCode::Success);
			Late.DeliveredTo = EPDServiceDelivery::Stash;
			Late.SaveState = EPDServiceSaveState::Saved;
			Test->TestTrue(TEXT("Late result after a timeout is accepted"), Context->Requests->NotifyResult(Late));
			Test->TestEqual(TEXT("Success shows where the item went and the save state"), Context->Status(),
				FText::Format(UPDServiceViewModel::Text(TEXT("Status.WithSave")), UPDServiceViewModel::Text(TEXT("Delivered.Stash")),
					UPDServiceViewModel::Text(TEXT("Save.Saved"))).ToString());
			Test->TestFalse(TEXT("Late result clears the retry"), VM->bCanRetry);
			Test->TestFalse(TEXT("The same result is handled once"), Context->Requests->NotifyResult(Late));

			// 거절: 사유와 부족분을 보인다.
			UPDServiceRequestSubsystem::FakeResponse.bSilent = false;
			UPDServiceRequestSubsystem::FakeResponse.Delay = 0.f;
			UPDServiceRequestSubsystem::FakeResponse.Code = EPDServiceResultCode::NotEnoughItems;
			Context->Send(EPDServiceType::Craft);
			ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDServiceIdle(Context, [Context]()
			{
				FAutomationTestBase* Test = Context->Test;
				UPDServiceViewModel* VM = Context->ViewModel;
				Test->TestTrue(TEXT("Reject arrives with the missing items"), VM->LastResult.Code == EPDServiceResultCode::NotEnoughItems && VM->LastResult.Missing.Num() == 1);
				const FString Status = Context->Status();
				Test->TestTrue(TEXT("Reject shows the reason"), Status.Contains(Context->Text(TEXT("Reject.NotEnoughItems"))));
				Test->TestTrue(TEXT("Reject shows the missing count"), Status.Contains(TEXT("2")));
				Test->TestFalse(TEXT("Reject does not offer a retry"), VM->bCanRetry);

				UPDServiceRequestSubsystem::FakeResponse.Code = EPDServiceResultCode::Success;
				UPDServiceRequestSubsystem::FakeResponse.Delivery = EPDServiceDelivery::Inventory;
				UPDServiceRequestSubsystem::FakeResponse.SaveState = EPDServiceSaveState::Pending;
				Context->Send(EPDServiceType::Buy);
				ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDServiceIdle(Context, [Context]()
				{
					FAutomationTestBase* Test = Context->Test;
					UPDServiceViewModel* VM = Context->ViewModel;
					Test->TestTrue(TEXT("Answer keeps the request ID and advances the revision"),
						VM->LastResult.RequestId == Context->RequestId && VM->LastResult.NewRevision == 5);
					Test->TestEqual(TEXT("Unsaved success is not shown as saved"), Context->Status(),
						FText::Format(UPDServiceViewModel::Text(TEXT("Status.WithSave")), UPDServiceViewModel::Text(TEXT("Delivered.Inventory")),
							UPDServiceViewModel::Text(TEXT("Save.Pending"))).ToString());
					VM->ClearStatus();
					Test->TestTrue(TEXT("Closing the window clears the result"), Context->Status().IsEmpty());
					UPDServiceRequestSubsystem::FakeResponse.bSilent = true;
					Context->Send(EPDServiceType::Buy);
					ADD_LATENT_AUTOMATION_COMMAND(FWaitForPDServiceIdle(Context, [Context]()
					{
						auto* Requests = Context->Requests;
						auto* Test = Context->Test;
						Test->TestTrue(TEXT("The first controller owns the retry"), Requests->CanRetry());
						auto* Player = Requests->GetLocalPlayer();
						auto* Controller = Context->Instance->GetWorld()->SpawnActor<APDPlayerController>();
						Player->PlayerController = Controller;
						Requests->PlayerControllerChanged(Controller);
						Test->TestFalse(TEXT("An old controller's sale cannot be retried"), Requests->CanRetry());
						Test->TestFalse(TEXT("Its late result is ignored"), Requests->NotifyResult(Context->MakeServerResult(EPDServiceResultCode::Success)));
						Test->TestTrue(TEXT("New requests can be submitted"), Context->Send(EPDServiceType::Buy).Code == EPDServiceResultCode::Pending);
						Context->Cleanup();
					}));
				}));
			}));
		}));
	}));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceHostRoundTripTest, "PADO.UI.Service.HostRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDServiceHostRoundTripTest::RunTest(const FString&)
{
	auto Context = MakeShared<FServiceRequestTestContext>();
	Context->Instance = NewObject<UGameInstance>(GEngine);
	Context->Instance->AddToRoot();
	Context->Instance->InitializeStandalone();
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Context->Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Context->Instance->GetWorldContext(), Context->Instance, false);
	FString Error;
	ULocalPlayer* Player = Context->Instance->CreateLocalPlayer(0, Error, false);
	if (!TestNotNull(TEXT("Host local player"), Player)) return false;
	Player->ViewportClient = nullptr;
	APDPlayerController* Controller = Context->Instance->GetWorld()->SpawnActor<APDPlayerController>();
	// Bind only the local transport: no input asset setup or real viewport/HUD is needed here.
	Controller->Player = Player;
	Player->PlayerController = Controller;
	Controller->SetAsLocalPlayerController();
	Context->Requests = Player->GetSubsystem<UPDServiceRequestSubsystem>();
	Context->ViewModel = NewObject<UPDServiceViewModel>();
	Context->ViewModel->AddToRoot();
	Context->ViewModel->InitializeViewModel(Player);
	Context->Item = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo"), false);
	UPDServiceRequestSubsystem::FakeResponse = UPDServiceRequestSubsystem::FFakeResponse();
	const FPDServiceResult Result = Context->ViewModel->Request(Context->MakeRequest(EPDServiceType::Buy));
	TestTrue(TEXT("Real host endpoint responds synchronously without fake transport"), Result.Code == EPDServiceResultCode::NotInCamp && Result.RequestId > 0);
	TestTrue(TEXT("UI keeps rejection instead of overwriting it with Pending"), Context->ViewModel->LastResult.Code == EPDServiceResultCode::NotInCamp);
	TestFalse(TEXT("Host completion does not leave an outstanding request"), Context->Requests->IsBusy());
	TestFalse(TEXT("Host completion does not leave retry state"), Context->Requests->CanRetry());
	TestTrue(TEXT("UI displays server rejection"), Context->Status().Contains(Context->Text(TEXT("Reject.NotInCamp"))));
	Context->Cleanup();
	return true;
}
#endif
