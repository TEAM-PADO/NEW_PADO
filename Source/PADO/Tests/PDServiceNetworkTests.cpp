#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Character/PDPlayerController.h"
#include "HAL/PlatformTime.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"

namespace PDServiceNetworkTests
{
	struct FContext
	{
		FAutomationTestBase* Test = nullptr;
		UPDServiceViewModel* ViewModel = nullptr;
		TWeakObjectPtr<UPDServiceRequestSubsystem> Requests;
		double Started = FPlatformTime::Seconds();
		int64 RequestId = 0;
	};
}

// Opt-in game-client test: connect to a listen host using BP_PADOGameMode (no station state),
// then run Automation RunTests PADO.NPC.Service.NetworkRoundTrip. No fake transport is enabled.
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FPDServiceNetworkRoundTrip, TSharedPtr<PDServiceNetworkTests::FContext>, Context);
bool FPDServiceNetworkRoundTrip::Update()
{
	if (FPlatformTime::Seconds() - Context->Started > 30.0)
	{
		Context->Test->AddError(TEXT("Network service round trip did not finish within 30 seconds"));
		if (Context->ViewModel)
		{
			Context->ViewModel->DeinitializeViewModel();
			Context->ViewModel->RemoveFromRoot();
		}
		return true;
	}
	if (!Context->ViewModel)
	{
		for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
		{
			UWorld* World = WorldContext.World();
			if (!World || World->GetNetMode() != NM_Client || !World->GetGameInstance()) continue;
			ULocalPlayer* Player = World->GetGameInstance()->GetFirstGamePlayer();
			APDPlayerController* Controller = Player ? Cast<APDPlayerController>(Player->PlayerController) : nullptr;
			if (!Controller) continue;
			UPDServiceRequestSubsystem::FakeResponse = UPDServiceRequestSubsystem::FFakeResponse();
			Context->Requests = Player->GetSubsystem<UPDServiceRequestSubsystem>();
			Context->ViewModel = NewObject<UPDServiceViewModel>();
			Context->ViewModel->AddToRoot();
			Context->ViewModel->InitializeViewModel(Player);
			FPDServiceRequest Request;
			Request.Service = EPDServiceType::Buy;
			Request.NpcId = TEXT("NPC_Supplier");
			Request.TargetId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo"), false);
			const FPDServiceResult Receipt = Context->ViewModel->Request(Request);
			Context->RequestId = Receipt.RequestId;
			Context->Test->TestTrue(TEXT("Remote request is pending with a positive ID"), Receipt.Code == EPDServiceResultCode::Pending && Receipt.RequestId > 0);
			return false;
		}
		return false;
	}
	if (Context->Requests.IsValid() && Context->Requests->IsBusy()) return false;
	const FPDServiceResult& Result = Context->ViewModel->LastResult;
	Context->Test->TestTrue(TEXT("Actual owning-client RPC returns authoritative rejection"), Result.Code == EPDServiceResultCode::NotInCamp && Result.RequestId == Context->RequestId);
	Context->Test->TestTrue(TEXT("Actual client UI displays rejection"), Context->ViewModel->StatusText.ToString().Contains(UPDServiceViewModel::Text(TEXT("Reject.NotInCamp")).ToString()));
	Context->ViewModel->DeinitializeViewModel();
	Context->ViewModel->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceNetworkTest, "PADO.NPC.Service.NetworkRoundTrip",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDServiceNetworkTest::RunTest(const FString&)
{
	auto Context = MakeShared<PDServiceNetworkTests::FContext>();
	Context->Test = this;
	ADD_LATENT_AUTOMATION_COMMAND(FPDServiceNetworkRoundTrip(Context));
	return true;
}
#endif
