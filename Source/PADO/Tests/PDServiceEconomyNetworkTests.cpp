#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
#include "UI/NPC/Widget/PDNPCDesigner.h"
#include "Misc/AutomationTest.h"
#include "HAL/PlatformTime.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "TPSCharacterBase.h"
#include "UI/PDUISubsystem.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "UI/NPC/PDTradeViewModel.h"
#include "UI/NPC/Service/PDServiceRequestSubsystem.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"
#include "UI/Common/PDButtonBase.h"
#include "Blueprint/WidgetTree.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

namespace PDServiceEconomyNetworkTests
{
	UWorld* FindWorld(ENetMode Mode)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World() && Context.World()->GetNetMode() == Mode) return Context.World();
		}
		return nullptr;
	}
	struct FHost
	{
		double Start = FPlatformTime::Seconds();
		double LastDiagnostic = 0;
		TWeakObjectPtr<APDStationGameState> Station;
		TWeakObjectPtr<APDServiceNPC> Supplier;
		TSet<TWeakObjectPtr<APDPlayerController>> Prepared;
		TSet<TWeakObjectPtr<APDPlayerController>> QuestStage;
	};
	struct FClient
	{
		FAutomationTestBase* Test = nullptr;
		double Start = FPlatformTime::Seconds();
		int32 Step = 0;
		double LastDiagnostic = 0;
	};
}

// Opt-in isolated listen-server fixture, never used in a normal session or EditorContext suite.
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FPDServiceEconomyHostFixture, TSharedPtr<PDServiceEconomyNetworkTests::FHost>, State);
bool FPDServiceEconomyHostFixture::Update()
{
	using namespace PDServiceEconomyNetworkTests;
	if (FPlatformTime::Seconds() - State->Start > 90.0) return true;
	UWorld* World = FindWorld(NM_ListenServer);
	if (!World) return false;
	if (!State->Station.IsValid())
	{
		AGameStateBase* Previous = World->GetGameState();
		State->Station = World->SpawnActor<APDStationGameState>();
		World->SetGameState(State->Station.Get());
		if (Previous) Previous->Destroy();
	}
	FPDStationSnapshot* Snapshot = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(State->Station.Get());
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APDPlayerController* Controller = Cast<APDPlayerController>(It->Get());
		ATPSCharacterBase* Body = Controller ? Cast<ATPSCharacterBase>(Controller->GetPawn()) : nullptr;
		UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
		if (Controller && Body && Service && State->Prepared.Contains(Controller) && !State->QuestStage.Contains(Controller) && Service->GetRuntimeState().Money == 820)
		{
			UPDInventoryCommandComponent* Commands = Controller->GetInventoryCommandComponent();
			Commands->CloseContainer();
			UClass* Blacksmith = LoadClass<APDServiceNPC>(nullptr, TEXT("/Game/PADO/NPC/BP_BlacksmithNPC.BP_BlacksmithNPC_C"));
			APDServiceNPC* QuestNPC = Blacksmith ? World->SpawnActor<APDServiceNPC>(Blacksmith, Body->GetActorLocation() + FVector(100, 0, 0), FRotator::ZeroRotator) : nullptr;
			if (QuestNPC)
			{
				QuestNPC->SetReplicates(true);
				if (Commands->ServerOpenService(QuestNPC))
				{
					State->QuestStage.Add(Controller);
					UE_LOG(LogTemp, Display, TEXT("Service fixture switched to quest NPC for %s"), *GetNameSafe(Controller));
				}
			}
		}
		if (FPlatformTime::Seconds() - State->LastDiagnostic > 5.0)
		{
			State->LastDiagnostic = FPlatformTime::Seconds();
			UE_LOG(LogTemp, Display, TEXT("Service fixture: controller=%s pawn=%s body=%d state=%d prepared=%d"), *GetNameSafe(Controller), Controller ? *GetNameSafe(Controller->GetPawn()) : TEXT("none"), Body != nullptr, Controller && Controller->PlayerState != nullptr, State->Prepared.Num());
		}
		if (!Controller || !Body || !Controller->PlayerState || !Service || State->Prepared.Contains(Controller)) continue;
		const FVector Position(1000.f * (State->Prepared.Num() + 1), 0, 400);
		Body->GetCharacterMovement()->DisableMovement();
		Body->SetActorLocation(Position);
		FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(), TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Controller, true);
		Snapshot->Participants.AddDefaulted_GetRef().PlayerState = Controller->PlayerState;
		FindFProperty<FStructProperty>(UPDServiceComponent::StaticClass(), TEXT("RuntimeState"))
			->ContainerPtrToValuePtr<FPDServiceRuntimeState>(Service)->CompletedQuests.AddUnique(TEXT("Quest_FirstReturn"));
		Service->SetDebugRuntimeState(1000);
		if (!State->Supplier.IsValid())
		{
			UClass* NPCClass = LoadClass<APDServiceNPC>(nullptr, TEXT("/Game/PADO/NPC/BP_SupplierNPC.BP_SupplierNPC_C"));
			auto* Supplier = NPCClass ? World->SpawnActor<APDServiceNPC>(NPCClass, Position + FVector(100, 0, 0), FRotator::ZeroRotator) : nullptr;
			if (Supplier)
			{
				Supplier->Tags.AddUnique(TEXT("PD.Station.MenuService"));
				Supplier->SetReplicates(true);
				State->Supplier = Supplier;
			}
		}
		if (State->Supplier.IsValid() && Controller->GetInventoryCommandComponent()->ServerOpenService(State->Supplier.Get()))
		{
			State->Prepared.Add(Controller);
			State->Station->ForceNetUpdate();
			UE_LOG(LogTemp, Display, TEXT("Service fixture prepared %s"), *GetNameSafe(Controller));
		}
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceEconomyHostTest, "PADO.NPC.Service.NetworkEconomyHost",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDServiceEconomyHostTest::RunTest(const FString&)
{
	auto State = MakeShared<PDServiceEconomyNetworkTests::FHost>();
	ADD_LATENT_AUTOMATION_COMMAND(FPDServiceEconomyHostFixture(State));
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FPDServiceEconomyClientFlow, TSharedPtr<PDServiceEconomyNetworkTests::FClient>, State);
bool FPDServiceEconomyClientFlow::Update()
{
	using namespace PDServiceEconomyNetworkTests;
	if (FPlatformTime::Seconds() - State->Start > 45.0)
	{
		State->Test->AddError(FString::Printf(TEXT("Network economy timeout at step %d"), State->Step));
		return true;
	}
	UWorld* World = FindWorld(NM_Client);
	ULocalPlayer* Player = World && World->GetGameInstance() ? World->GetGameInstance()->GetFirstGamePlayer() : nullptr;
	APlayerController* Controller = Player ? Player->PlayerController.Get() : nullptr;
	UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	UPDServiceRequestSubsystem* Requests = Player ? Player->GetSubsystem<UPDServiceRequestSubsystem>() : nullptr;
	UPDUISubsystem* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	UPDTradeViewModel* Model = UI ? UI->FindOrCreateViewModel<UPDTradeViewModel>() : nullptr;
	UPDInventoryComponent* Inventory = Controller && Controller->PlayerState ? Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	if (FPlatformTime::Seconds() - State->LastDiagnostic > 5.0)
	{
		State->LastDiagnostic = FPlatformTime::Seconds();
		UE_LOG(LogTemp, Display, TEXT("Service client: step=%d service=%d model=%d known=%d busy=%d inventory=%d money=%lld backend=%d"), State->Step, Service != nullptr, Model != nullptr, Model && Model->bSnapshotKnown, Model && Model->bBusy, Inventory != nullptr, Service ? Service->GetRuntimeState().Money : -1, Model && Model->OnNativeRequest.IsBound());
		if (Controller)
		{
			const UPDInventoryCommandComponent* Commands = Controller->FindComponentByClass<UPDInventoryCommandComponent>();
			UE_LOG(LogTemp, Display, TEXT("Service client NPC: %s"), Commands ? *GetNameSafe(Commands->GetOpenedService()) : TEXT("no commands"));
			const APDServiceNPC* CurrentNPC = Commands ? Cast<APDServiceNPC>(Commands->GetOpenedService()) : nullptr;
			UE_LOG(LogTemp, Display, TEXT("Service row: %s"), CurrentNPC ? *CurrentNPC->GetDataHandle().RowName.ToString() : TEXT("none"));
			for (TObjectIterator<UPDNPCTradeWidget> It; It; ++It)
			{
				if (It->GetOwningPlayer() != Controller) continue;
				UE_LOG(LogTemp, Display, TEXT("Service screen %s active=%d"), *It->GetName(), It->IsActivated());
			}
		}
	}
	if (!Service || !Requests || !Model || !Inventory || !Model->bSnapshotKnown || Model->bBusy) return false;
	const FGameplayTag ItemId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Equipment.Vest.Basic"));
	if (State->Step == 0)
	{
		// NullRHI never paints Slate, so animated stack transitions cannot finish in this fixture.
		for (TObjectIterator<UCommonActivatableWidgetContainerBase> It; It; ++It)
		{
			if (It->GetOwningPlayer() == Controller) It->SetTransitionDuration(0.f);
		}
		if (Service->GetRuntimeState().Money != 1000 || !Model->OnNativeRequest.IsBound()) return false;
		UPDServiceRequestSubsystem::FakeResponse = UPDServiceRequestSubsystem::FFakeResponse();
		State->Test->TestTrue(TEXT("Actual NPC UI offers the initial vest"), Model->SelectOffer(ItemId.GetTagName()));
		State->Test->TestTrue(TEXT("Actual NPC UI submits purchase"), Model->ConfirmTrade());
		State->Step = 1;
		return false;
	}
	if (State->Step == 1)
	{
		State->Test->TestEqual(TEXT("Remote purchase grants exactly one vest"), Inventory->CountByItemId(ItemId), 1);
		State->Test->TestEqual(TEXT("Owner-only runtime wallet matches authoritative price"), Service->GetRuntimeState().Money, static_cast<int64>(640));
		const auto* Stack = Inventory->GetContainer().GetEntries().FindByPredicate([ItemId](const auto& Entry) { return Entry.Item.ItemId == ItemId; });
		if (!State->Test->TestNotNull(TEXT("Purchased item is in the replicated bag"), Stack)) return true;
		FPDServiceRequest Sale;
		Sale.bInventorySale = true;
		Sale.Service = EPDServiceType::Sell;
		Sale.NpcId = TEXT("NPC_Supplier");
		Sale.TargetId = ItemId;
		Sale.Quantity = 1;
		Sale.ViewRevision = Service->GetRuntimeState().Revision;
		Sale.SourceSlots = {{false, Stack->SlotIndex, 1, Stack->Item.InstanceId}};
		const auto Receipt = Requests->RequestService(Sale);
		if (!State->Test->TestEqual(TEXT("Inventory sale is sent to the server"), Receipt.Code, EPDServiceResultCode::Pending)) return true;
		State->Step = 2;
		return false;
	}
	if (State->Step == 2)
	{
		if (Requests->IsBusy() || Service->GetRuntimeState().Money != 820 || Inventory->CountByItemId(ItemId) != 0
			|| Model->Snapshot.Credits != 820) return false;
		State->Test->TestEqual(TEXT("Remote sale removes exactly the owned instance"), Inventory->CountByItemId(ItemId), 0);
		State->Test->TestEqual(TEXT("Remote sale credits exactly half purchase price"), Service->GetRuntimeState().Money, static_cast<int64>(820));
		State->Test->TestEqual(TEXT("Trade snapshot matches replicated wallet"), Model->Snapshot.Credits, static_cast<int64>(820));
		State->Step = 3;
		return false;
	}
	if (State->Step == 3)
	{
		UPDInventoryCommandComponent* Commands = Controller->FindComponentByClass<UPDInventoryCommandComponent>();
		const APDServiceNPC* NPC = Commands ? Cast<APDServiceNPC>(Commands->GetOpenedService()) : nullptr;
		if (!NPC || NPC->GetDataHandle().RowName != FName(TEXT("NPC_Blacksmith"))) return false;
		for (TObjectIterator<UPDNPCTradeWidget> It; It; ++It)
		{
			if (It->GetOwningPlayer() != Controller || !It->IsActivated()) continue;
			It->ShowQuestTab();
			TArray<UWidget*> Widgets;
			PDNPCDesigner::GetLayout(*It)->WidgetTree->GetAllWidgets(Widgets);
			const FTextProperty* Label = FindFProperty<FTextProperty>(UPDButtonBase::StaticClass(), TEXT("ButtonText"));
			for (UWidget* Widget : Widgets)
			{
				UPDButtonBase* Button = Cast<UPDButtonBase>(Widget);
				if (!Button || !Button->GetIsEnabled() || !Label->GetPropertyValue_InContainer(Button).EqualTo(UPDServiceViewModel::Text(TEXT("Quest.Accept")))) continue;
				Button->OnClicked().Broadcast();
				State->Step = 4;
				return false;
			}
		}
		return false;
	}
	if (!Service->GetRuntimeState().AcceptedQuests.Contains(FName(TEXT("Quest_FirstAmmo")))) return false;
	State->Test->TestEqual(TEXT("Remote quest acceptance charges nothing"), Service->GetRuntimeState().Money, static_cast<int64>(820));
	State->Test->TestFalse(TEXT("Remote quest acceptance does not complete First Ammo"), Service->GetRuntimeState().CompletedQuests.Contains(TEXT("Quest_FirstAmmo")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceEconomyClientTest, "PADO.NPC.Service.NetworkEconomyClient",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FPDServiceEconomyClientTest::RunTest(const FString&)
{
	auto State = MakeShared<PDServiceEconomyNetworkTests::FClient>();
	State->Test = this;
	ADD_LATENT_AUTOMATION_COMMAND(FPDServiceEconomyClientFlow(State));
	return true;
}
#endif
