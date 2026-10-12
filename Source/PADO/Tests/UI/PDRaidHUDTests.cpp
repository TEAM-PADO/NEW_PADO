#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UI/PDUISettings.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "Character/PDPlayerState.h"
#include "Core/Raid/PDRaidGameState.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameMode.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/PDWorldItemActor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidHUDExtractionTest, "PADO.UI.RaidHUD.ExtractionSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRaidHUDExtractionTest::RunTest(const FString&)
{
	TArray<FPDRaidHUDExtraction> Points;
	for (int32 I = 0; I < 3; ++I)
	{
		auto& Point = Points.AddDefaulted_GetRef();
		Point.Id = FName(*FString::Printf(TEXT("Exit%d"), I));
		Point.Name = FText::FromName(Point.Id);
		Point.Location = FVector(I * 100, 0, 0);
	}
	TestEqual(TEXT("Nearest exit is chosen from the pawn location"), UPDRaidHUDViewModel::FindNearestExtraction(Points, FVector(180,0,0)), 2);
	TestEqual(TEXT("No exit does not invent one"), UPDRaidHUDViewModel::FindNearestExtraction({}, FVector::ZeroVector), INDEX_NONE);
	auto* VM = NewObject<UPDRaidHUDViewModel>();
	VM->SetExtractionPoints(Points);
	VM->SelectedExtraction = Points[0].Id;
	VM->ToggleExtractionList();
	TestTrue(TEXT("First O opens the list"), VM->bExtractionListOpen);
	TestEqual(TEXT("First O keeps the current selection"), VM->SelectedExtraction, Points[0].Id);
	VM->ToggleExtractionList();
	TestEqual(TEXT("Second O advances one exit"), VM->SelectedExtraction, Points[1].Id);
	VM->AdvanceUI(GetDefault<UPDUISettings>()->ExtractionListFoldSeconds + .1f);
	TestFalse(TEXT("Idle list folds"), VM->bExtractionListOpen);
	VM->ToggleExtractionList();
	TestEqual(TEXT("Reopening keeps selection"), VM->SelectedExtraction, Points[1].Id);
	Points[1].bAvailable = false;
	VM->SetExtractionPoints(Points);
	TestEqual(TEXT("Unavailable exit is not automatically changed"), VM->SelectedExtraction, Points[1].Id);
	TestFalse(TEXT("Unavailable exit reports its actual state"), VM->GetSelectedExtraction()->bAvailable);
	Points.RemoveAt(1);
	VM->SetExtractionPoints(Points);
	TestNotNull(TEXT("Removed selected exit retains its name"), VM->GetSelectedExtraction());
	TestFalse(TEXT("Removed selected exit becomes unavailable"), VM->GetSelectedExtraction()->bAvailable);
	VM->HandleWorldChanged();
	TestTrue(TEXT("Travel clears old exits"), VM->Extractions.IsEmpty());
	TestFalse(TEXT("Travel clears old raid clock"), VM->HasRaidClock());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidHUDCandidateTest, "PADO.UI.RaidHUD.AmmoCandidate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRaidHUDCandidateTest::RunTest(const FString&)
{
	auto* VM = NewObject<UPDRaidHUDViewModel>();
	const FGameplayTag Basic = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
	const FGameplayTag Advanced = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Advanced"));
	FPDRaidHUDItem A; A.ItemId = Basic; A.Count = 30;
	FPDRaidHUDItem B; B.ItemId = Advanced; B.Count = 12;
	VM->AmmoChoices = { A, B };
	VM->CandidateAmmo = Basic;
	VM->LoadedAmmoId = Basic;
	VM->LoadedAmmo = 8;
	VM->bAmmoListOpen = true;
	VM->CycleAmmo(1);
	TestTrue(TEXT("Wheel changes only candidate"), VM->CandidateAmmo == Advanced);
	TestTrue(TEXT("Wheel leaves actual loaded ammo unchanged"), VM->LoadedAmmoId == Basic);
	TestEqual(TEXT("Wheel leaves ammo quantity unchanged"), VM->LoadedAmmo, 8);
	VM->CycleAmmo(1);
	TestTrue(TEXT("Wheel wraps"), VM->CandidateAmmo == Basic);
	TestTrue(TEXT("Esc consumes exactly one list cancellation"), VM->CancelLists());
	TestFalse(TEXT("Following Esc may open the menu"), VM->CancelLists());
	VM->ToggleAmmoList();
	TestFalse(TEXT("No controller or weapon cannot open a usable list"), VM->bAmmoListOpen);
	TestFalse(TEXT("Missing time is not shown as a live raid clock"), VM->HasRaidClock());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidHUDRenderTest, "PADO.UI.RaidHUD.StateAndRender",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRaidHUDRenderTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* PC = World->SpawnActor<APlayerController>();
	auto* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	auto* PS = Body->GetPlayerState<APDPlayerState>();
	TestTrue(TEXT("Test pawn has a usable hand socket"), PDCharacterTestUtils::ConfigureHolderSocket(Body));
	PC->PlayerState = PS;
	PC->SetPawn(Body);
	auto* Player = NewObject<ULocalPlayer>(GEngine);
	Player->PlayerController = PC;
	auto* State = World->SpawnActor<APDRaidGameState>();
	World->SetGameState(State);
	State->SetMatchState(MatchState::InProgress);
	auto* VM = NewObject<UPDRaidHUDViewModel>();
	VM->AddToRoot();
	VM->InitializeViewModel(Player);
	VM->Refresh();
	TestEqual(TEXT("Real health attributes reach the HUD"), VM->Health, PS->GetHealthAttributes()->GetHealth());
	TestEqual(TEXT("Empty equipment keeps two slots"), VM->Weapons.Num(), 2);
	TestEqual(TEXT("Empty inventory keeps four quickslots"), VM->Quickslots.Num(), 4);
	// 실제 카탈로그와 인벤토리를 통해 장착·탄창·예비탄·퀵슬롯을 대조한다.
	UPDInventoryComponent* Inventory = PS->GetInventoryComponent();
	auto* Rifle = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle.DA_Item_AssaultRifle"));
	if (TestNotNull(TEXT("Actual weapon definition loads"), Rifle))
	{
		// 실제 무기의 소켓 덮어쓰기를 시험용 손 메시에도 제공한다. 게임 에셋은 바꾸지 않는다.
		if (!Rifle->Presentation.HolderSocketNameOverride.IsNone())
		{
			if (auto* Attachment = Cast<UStaticMeshComponent>(Body->GetHeldItemComponent()->GetAttachmentComponent()))
			{
				auto* Socket = NewObject<UStaticMeshSocket>(Attachment->GetStaticMesh());
				Socket->SocketName = Rifle->Presentation.HolderSocketNameOverride;
				Attachment->GetStaticMesh()->Sockets.Add(Socket);
			}
		}
		AddInfo(FString::Printf(TEXT("Weapon %s socket override %s, hands blocked %d"), *Rifle->ItemId.ToString(), *Rifle->Presentation.HolderSocketNameOverride.ToString(), Body->GetHeldItemComponent()->AreHandsBlocked()));
		const auto* Magazine = Rifle->FindTrait<UPDItemMagazineTrait>();
		if (TestNotNull(TEXT("Weapon has magazine data"), Magazine))
		{
			FPDPersonalItemSnapshot Snapshot;
			for (int32 I = 0; I < 2; ++I)
			{
				auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
				Entry.SlotIndex = I;
				Entry.Item = FPDItemInstance::MakeNew(Rifle->ItemId, 1);
				Entry.Item.LoadedAmmo = FMath::Min(7, Magazine->Capacity);
				Entry.Item.LoadedAmmoItemId = Magazine->StartingAmmoItemId;
			}
			FString Error;
			TestTrue(TEXT("Server restores two real weapons"), Inventory->ServerApplySnapshot(Snapshot, Error));
			if (!Error.IsEmpty()) AddInfo(Error);
			const FGameplayTag Basic = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
			const FGameplayTag Advanced = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Advanced"));
			TestTrue(TEXT("Server supplies basic ammo"), Inventory->ServerCreateItem(Basic, 120) == EPDItemContainerResult::Success);
			TestTrue(TEXT("Server supplies advanced ammo"), Inventory->ServerCreateItem(Advanced, 30) == EPDItemContainerResult::Success);
			TestTrue(TEXT("Server selects the first weapon"), Inventory->ServerSelectEquipmentSlot(0));
			VM->Refresh();
			TestEqual(TEXT("Actual selected equipment reaches HUD"), VM->SelectedWeapon, 0);
			TestTrue(TEXT("Equipped item ID reaches HUD"), VM->Weapons[0].ItemId == Rifle->ItemId);
			TestTrue(TEXT("Magazine exists in HUD"), VM->bHasMagazine);
			if (const auto* Held = Body->GetHeldItemComponent()->GetHeldItem())
			{
				if (const auto* ActualMagazine = Held->GetMagazineComponent())
					TestEqual(TEXT("Actual magazine value reaches HUD"), VM->LoadedAmmo, ActualMagazine->GetCurrentMagazineAmmo());
			}
			else AddError(FString::Printf(TEXT("Test weapon was not equipped (pawn %s, catalog %s)."), *GetNameSafe(PS->GetPawn()), *GetNameSafe(Inventory->GetOwner())));
			TestEqual(TEXT("Reserve is only the loaded ammo type"), VM->ReserveAmmo, Inventory->CountByItemId(VM->LoadedAmmoId));
			const int32 LoadedBeforeConfirm = VM->LoadedAmmo;
			const int32 RevisionBeforeConfirm = Inventory->GetRevision();
			VM->ToggleAmmoList();
			VM->ToggleAmmoList();
			VM->Refresh();
			TestEqual(TEXT("Same ammo confirmation does not start a reload"), VM->LoadedAmmo, LoadedBeforeConfirm);
			TestEqual(TEXT("Same ammo confirmation does not change inventory"), Inventory->GetRevision(), RevisionBeforeConfirm);
			VM->ToggleAmmoList();
			TestTrue(TEXT("Actual compatible ammo opens the list"), VM->bAmmoListOpen);
			const int32 AmmoBefore = Inventory->CountByItemId(Basic);
			VM->CycleAmmo(1);
			TestEqual(TEXT("Candidate selection never consumes actual ammo"), Inventory->CountByItemId(Basic), AmmoBefore);
			VM->CancelLists();
			TestTrue(TEXT("Server swaps to the second weapon"), Inventory->ServerSelectEquipmentSlot(1));
			VM->Refresh();
			TestEqual(TEXT("Server swap updates HUD slot number"), VM->SelectedWeapon, 1);
			TestFalse(TEXT("Weapon swap closes ammo candidate list"), VM->bAmmoListOpen);
			const FGameplayTag Heal = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"));
			Inventory->ServerCreateItem(Heal, 3);
			const auto* Entry = Inventory->GetContainer().GetEntries().FindByPredicate([Heal](const auto& E) { return E.Item.ItemId == Heal; });
			if (TestNotNull(TEXT("Actual recovery item exists"), Entry))
			{
				FPDInventoryCommand Command;
				Command.Type = EPDInventoryCommandType::RegisterQuickslot;
				Command.SourceSlot = Entry->SlotIndex;
				Command.ExpectedSourceId = Entry->Item.InstanceId;
				Command.ExpectedSourceQuantity = Entry->Item.Quantity;
				Command.TargetSlot = 0;
				TestTrue(TEXT("Server registers a recovery item"), Inventory->ServerExecuteCommand(Command).Status == EPDInventoryCommandStatus::Applied);
				VM->Refresh();
				TestEqual(TEXT("Quickslot shows actual combined inventory quantity"), VM->Quickslots[0].Count, Inventory->CountByItemId(Heal));
			}
		}
	}
	TestEqual(TEXT("Absent camera safely returns zero"), NewObject<UPDRaidHUDViewModel>()->GetCameraYaw(), 0.f);
	auto* Guest = World->SpawnActor<APDPlayerState>();
	Guest->SetPlayerName(TEXT("Guest"));
	State->PlayerArray.AddUnique(Guest);
	VM->SetMemberStatus(Guest, EPDRaidHUDMemberStatus::Disconnected);
	State->PlayerArray.Remove(Guest);
	VM->Refresh();
	TestTrue(TEXT("Disconnected member keeps its HUD slot"), VM->Members.ContainsByPredicate([](const auto& M) { return M.Status == EPDRaidHUDMemberStatus::Disconnected; }));
	VM->SetRaidEndServerTime(State->GetServerWorldTimeSeconds() + 768.);
	TestEqual(TEXT("Raid clock uses server time"), VM->GetRemainingSeconds(), 768);
	TArray<FPDRaidHUDExtraction> Points;
	auto& Exit = Points.AddDefaulted_GetRef(); Exit.Id = TEXT("West"); Exit.Name = FText::FromString(TEXT("West checkpoint"));
	VM->SetExtractionPoints(Points);
	VM->SelectedExtraction = Exit.Id;
	auto* Screen = CreateWidget<UPDRaidHUDWidget>(Instance, UPDRaidHUDWidget::StaticClass());
	Screen->AddToRoot();
	const auto SlateWidget = Screen->TakeWidget();
	Screen->ViewModel = VM;
	Screen->WeaponBlend[0] = 1.f;
	Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), .19f);
	TestTrue(TEXT("Weapon transition passes through an intermediate frame"), Screen->WeaponBlend[1] > 0.f && Screen->WeaponBlend[1] < 1.f);
	Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), .21f);
	TestEqual(TEXT("Weapon transition reaches the replicated selection"), Screen->WeaponBlend[1], 1.f);
	TestTrue(TEXT("HUD retains gameplay input"), Screen->GetDesiredInputConfig()->GetInputMode() == ECommonInputMode::Game);
	TestNotNull(TEXT("String table is referenced for cooking"), Screen->TextTable.Get());
	if (FApp::CanEverRender())
	{
		FWidgetRenderer Renderer(false);
		for (const auto DrawSize : { FVector2D(1600,900), FVector2D(1280,720), FVector2D(1024,768) })
		{
			auto* Target = Renderer.DrawWidget(SlateWidget, DrawSize);
			if (!Target) { AddInfo(TEXT("Rendering unavailable; image check skipped.")); break; }
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
			{
				const FString Path = FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD") /
					FString::Printf(TEXT("HUD_%dx%d.png"), int32(DrawSize.X), int32(DrawSize.Y));
				TestTrue(TEXT("Rendered HUD saved"), FFileHelper::SaveArrayToFile(Bytes, *Path));
			}
		}
		VM->ToggleAmmoList();
		if (auto* Target = Renderer.DrawWidget(SlateWidget, FVector2D(1280,720)))
		{
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
				TestTrue(TEXT("Ammo choice rendering saved"), FFileHelper::SaveArrayToFile(Bytes, *(FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD/HUD_AmmoList.png"))));
		}
		// 거점처럼 일반 GameState를 쓰는 월드에서도 공통 HUD가 그려지는지 확인한다.
		World->SetGameState(World->SpawnActor<AGameStateBase>());
		VM->CancelLists();
		if (auto* Target = Renderer.DrawWidget(SlateWidget, FVector2D(1280,720)))
		{
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
				TestTrue(TEXT("Base HUD rendering saved"), FFileHelper::SaveArrayToFile(Bytes, *(FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD/HUD_Base.png"))));
		}
	}
	Screen->RemoveFromRoot();
	VM->DeinitializeViewModel();
	VM->RemoveFromRoot();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Instance->RemoveFromRoot();
	return true;
}

#endif
