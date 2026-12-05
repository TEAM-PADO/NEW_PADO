#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/AssetManager.h"
#include "NativeGameplayTags.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDServicePurchaseRules.h"
#include "NPC/Service/PDServiceCraftRules.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Item/Trait/PDItemAmmoTrait.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "NPC/PDServiceNPC.h"
#include "Character/PDPlayerController.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/Struct/PDInventoryServiceTransaction.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Core/Station/PDStationGameState.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "UObject/UnrealType.h"

namespace PDServiceEconomyTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Product, "Test.Service.Product");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Material, "Test.Service.Material");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDServiceEconomyTest, "PADO.NPC.Service.Economy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDServiceEconomyTest::RunTest(const FString&)
{
	using namespace PDServiceEconomyTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("World"), World)) return false;
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	Controller->PlayerState = Body->GetPlayerState();
	Controller->Possess(Body);
	APDStationGameState* Station = World->SpawnActor<APDStationGameState>();
	World->SetGameState(Station);
	FPDStationSnapshot* StationState = FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
	StationState->Participants.AddDefaulted_GetRef().PlayerState = Controller->PlayerState;
	FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(), TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(Controller, true);
	UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Body);
	UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
	TArray<UPDItemDefinition*> Definitions;
	for (const FGameplayTag ItemId : {Product.GetTag(), Material.GetTag()})
	{
		UPDItemDefinition* Definition = NewObject<UPDItemDefinition>();
		Definition->ItemId = ItemId;
		Definition->MaxStackSize = 20;
		Definition->Weight = 1.f;
		Definitions.Add(Definition);
	}
	FString Error;
	TestTrue(TEXT("Catalog initializes"), Catalog->Initialize(Definitions, Error));
	Inventory->SetCatalogOverride(Catalog);
	UPDServiceComponent* Service = Controller->FindComponentByClass<UPDServiceComponent>();
	UDataTable* Items = NewObject<UDataTable>();
	Items->RowStruct = FPDServiceItemData::StaticStruct();
	FPDServiceItemData ProductRow;
	ProductRow.ItemId = Product;
	ProductRow.bBuyable = true;
	ProductRow.bInitiallyUnlocked = true;
	ProductRow.BuyPrice = 10;
	ProductRow.SellPrice = 5;
	ProductRow.CraftNPC = TEXT("NPC_Test");
	ProductRow.CraftYield = 2;
	FPDServiceIngredient Ingredient;
	Ingredient.ItemId = Material;
	Ingredient.Count = 3;
	ProductRow.Materials.Add(Ingredient);
	Items->AddRow(TEXT("Product"), ProductRow);
	Service->ServiceItems = Items;
	UDataTable* NPCs = NewObject<UDataTable>();
	NPCs->RowStruct = FPDNPCData::StaticStruct();
	FPDNPCData NPCData;
	NPCData.Services = {EPDNPCService::Buy, EPDNPCService::Sell, EPDNPCService::Craft, EPDNPCService::CoreCraft};
	NPCs->AddRow(TEXT("NPC_Test"), NPCData);
	APDServiceNPC* NPC = World->SpawnActor<APDServiceNPC>(FVector(100, 0, 0), FRotator::ZeroRotator);
	NPC->SetData(NPCs, TEXT("NPC_Test"));
	TestTrue(TEXT("NPC session opens"), Controller->GetInventoryCommandComponent()->ServerOpenService(NPC));
	FPDServiceRequest Request;
	Request.NpcId = TEXT("NPC_Test");
	Request.TargetId = Product;
	Request.Service = EPDServiceType::Buy;
	Request.Quantity = 3;
	const auto Send = [&]()
	{
		++Request.RequestId;
		Request.ViewRevision = Service->RuntimeState.Revision;
		return Service->HandleRequest(Request);
	};
	const int32 InitialRevision = Inventory->GetRevision();
	TestTrue(TEXT("No money rejects"), Send().Code == EPDServiceResultCode::NotEnoughMoney);
	TestEqual(TEXT("Failed purchase changes no inventory"), Inventory->GetRevision(), InitialRevision);
	Service->RuntimeState.Money = 100;
	const FPDServiceResult Bought = Send();
	TestTrue(TEXT("Purchase succeeds"), Bought.IsSuccess());
	TestEqual(TEXT("Authoritative price charged"), Service->RuntimeState.Money, static_cast<int64>(70));
	TestEqual(TEXT("All purchased items granted"), Inventory->CountByItemId(Product), 3);
	TestEqual(TEXT("One inventory commit per service"), Inventory->GetRevision(), InitialRevision + 1);
	TestTrue(TEXT("No fabricated save confirmation"), Bought.SaveState == EPDServiceSaveState::None);
	TestTrue(TEXT("Success replay preserves original result"), Service->HandleRequest(Request).InventoryRevision == Bought.InventoryRevision);
	TestEqual(TEXT("Replay never charges again"), Service->RuntimeState.Money, static_cast<int64>(70));
	Request.Service = EPDServiceType::Sell;
	Request.Quantity = 1;
	FPDServiceSlot Slot;
	Slot.SlotIndex = Inventory->GetContainer().GetEntries()[0].SlotIndex;
	Slot.InstanceId = Inventory->GetContainer().GetEntries()[0].Item.InstanceId;
	Slot.Quantity = 2;
	Request.SourceSlots = {Slot};
	TestTrue(TEXT("Partial stack sale succeeds"), Send().IsSuccess());
	TestEqual(TEXT("Sale credits server price"), Service->RuntimeState.Money, static_cast<int64>(80));
	TestEqual(TEXT("Partial sale preserves remainder"), Inventory->CountByItemId(Product), 1);
	Request.SourceSlots[0].InstanceId = FGuid::NewGuid();
	TestTrue(TEXT("Slot ABA identity mismatch rejects"), Send().Code == EPDServiceResultCode::NotOwned);
	Request.SourceSlots[0] = Slot;
	Request.SourceSlots = {Slot, Slot};
	TestTrue(TEXT("Repeated sale slot rejects entire operation"), Send().Code == EPDServiceResultCode::NotOwned);
	TestEqual(TEXT("Failed sale leaves wallet untouched"), Service->RuntimeState.Money, static_cast<int64>(80));
	Request.SourceSlots = {Slot};
	Request.SourceSlots[0].Quantity = 1;
	ProductRow.SellPrice = 0;
	Items->AddRow(TEXT("Product"), ProductRow);
	TestTrue(TEXT("Zero-value item sale rejects (#20)"), Send().Code == EPDServiceResultCode::NotSellable);
	ProductRow.SellPrice = 5;
	ProductRow.SupplySellPrice = 0;
	Items->AddRow(TEXT("Product"), ProductRow);
	TestTrue(TEXT("Sale ignores supply provenance and uses SellPrice"), Send().IsSuccess());
	TestEqual(TEXT("Provenance-free sale credits SellPrice"), Service->RuntimeState.Money, static_cast<int64>(85));
	ProductRow.SupplySellPrice = -1;
	// Keep one product in the bag for the craft yield checks below.
	Inventory->ServerCreateItem(Product, 1);
	ProductRow.bInitiallyUnlocked = false;
	Items->AddRow(TEXT("Product"), ProductRow);
	Request.Service = EPDServiceType::Buy;
	Request.SourceSlots.Reset();
	TestTrue(TEXT("Locked purchases reject"), Send().Code == EPDServiceResultCode::Locked);
	Service->RuntimeState.UnlockedItems.AddTag(Product);
	Inventory->ServerCreateItem(Material, 1);
	Inventory->ServerCreateInStash(Material, 2);
	Request.Service = EPDServiceType::Craft;
	const FPDServiceResult Crafted = Send();
	TestTrue(TEXT("Craft uses bag then stash"), Crafted.IsSuccess());
	TestEqual(TEXT("Craft consumes all requested material"), Inventory->CountIncludingStash(Material), 0);
	TestEqual(TEXT("Craft grants yield"), Inventory->CountByItemId(Product), 3);
	TestEqual(TEXT("Craft does not charge money"), Service->RuntimeState.Money, static_cast<int64>(85));
	const FPDServiceResult Missing = Send();
	TestTrue(TEXT("Missing materials report exact deficit"), Missing.Code == EPDServiceResultCode::NotEnoughItems && Missing.Missing.Num() == 1 && Missing.Missing[0].Count == 3);
	Inventory->ServerCreateInStash(Material, 9);
	Request.Quantity = 3;
	const int32 BeforeBatch = Inventory->CountIncludingStash(Product);
	const FPDServiceResult Batch = Send();
	TestTrue(TEXT("Multiple craft repetitions succeed atomically"), Batch.IsSuccess());
	TestEqual(TEXT("Batch grants yield times repetitions"), Inventory->CountIncludingStash(Product), BeforeBatch + 6);
	TestEqual(TEXT("Batch consumes all required materials"), Inventory->CountIncludingStash(Material), 0);
	Service->HandleRequest(Request);
	TestEqual(TEXT("Replayed batch grants only once"), Inventory->CountIncludingStash(Product), BeforeBatch + 6);
	Inventory->ServerCreateInStash(Material, 8);
	const int32 BatchRevision = Inventory->GetRevision();
	const FPDServiceResult BatchMissing = Send();
	TestTrue(TEXT("Batch reports scaled deficit"), BatchMissing.Code == EPDServiceResultCode::NotEnoughItems && BatchMissing.Missing.Num() == 1 && BatchMissing.Missing[0].Count == 1);
	TestEqual(TEXT("Failed batch leaves inventory unchanged"), Inventory->GetRevision(), BatchRevision);
	Request.Quantity = MAX_int32;
	TestTrue(TEXT("Overflowing material requirement is rejected"), Send().Code == EPDServiceResultCode::InvalidRequest);
	Request.Quantity = 1;
	FPDServiceItemData DuplicateRecipe = ProductRow;
	DuplicateRecipe.Materials.Add(ProductRow.Materials[0]);
	Items->AddRow(TEXT("Product"), DuplicateRecipe);
	const auto Preview = FPDServiceCraftRecipe::Evaluate(DuplicateRecipe, *Catalog, *Inventory);
	TestTrue(TEXT("A duplicate ingredient disallows the recipe even when each row has enough materials"),
		!Preview.IsValid() && !Preview.IsMissingMaterials() && Preview.MaximumBatches == 0);
	TestTrue(TEXT("The server rejects that same duplicate recipe"), Send().Code == EPDServiceResultCode::InvalidRequest);
	TestEqual(TEXT("A malformed recipe never consumes material"), Inventory->CountIncludingStash(Material), 8);
	Items->AddRow(TEXT("Product"), ProductRow);
	// Consume the eight remaining materials before testing a separate core recipe.
	FPDInventoryServiceTransaction ClearMaterials;
	ClearMaterials.ExpectedRevision = Inventory->GetRevision();
	ClearMaterials.Consume.Add(Material, 8);
	bool bDeliveredToStash = false;
	TestTrue(TEXT("Clear batch fixture"), Inventory->ServerApplyServiceTransaction(ClearMaterials, bDeliveredToStash) == EPDItemContainerResult::Success);
	Inventory->ServerCreateInStash(Material, 3);
	Request.Service = EPDServiceType::CoreCraft;
	TestTrue(TEXT("Core crafting uses the same atomic path"), Send().IsSuccess());

	FPDInventoryReplicatedState* State = FindFProperty<FStructProperty>(UPDInventoryComponent::StaticClass(), TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Inventory);
	State->Container = FPDItemContainer(1, 1.f);
	State->Stash = FPDItemContainer(1, 0.f);
	State->Container.TryAddAll(FPDItemInstance::MakeNew(Material, 1), *Catalog);
	Request.Service = EPDServiceType::Buy;
	Request.Quantity = 2;
	TestTrue(TEXT("Whole grant falls back to stash"), Send().DeliveredTo == EPDServiceDelivery::Stash);
	TestEqual(TEXT("Fallback does not split across stores"), Inventory->CountByItemId(Product), 0);
	State->Stash = FPDItemContainer(1, 0.f);
	State->Stash.TryAddAll(FPDItemInstance::MakeNew(Material, 20), *Catalog);
	const int64 MoneyBefore = Service->RuntimeState.Money;
	const int32 RevisionBefore = Inventory->GetRevision();
	Request.Quantity = 1;
	TestTrue(TEXT("Both destinations full rejects"), Send().Code == EPDServiceResultCode::NoSpace);
	TestEqual(TEXT("No-space purchase never charges"), Service->RuntimeState.Money, MoneyBefore);
	TestEqual(TEXT("No-space purchase never commits"), Inventory->GetRevision(), RevisionBefore);
	State->Container = FPDItemContainer(1, 2.f);
	State->Stash = FPDItemContainer(1, 0.f);
	State->Container.TryAddAll(FPDItemInstance::MakeNew(Material, 2), *Catalog);
	State->Stash.TryAddAll(FPDItemInstance::MakeNew(Material, 2), *Catalog);
	ProductRow.Materials[0].Count = 1;
	ProductRow.CraftYield = 3;
	Items->AddRow(TEXT("Product"), ProductRow);
	Request.Service = EPDServiceType::Craft;
	TestTrue(TEXT("No-space craft rejects after testing deductions"), Send().Code == EPDServiceResultCode::NoSpace);
	TestEqual(TEXT("No-space craft keeps all materials"), Inventory->CountIncludingStash(Material), 4);
	Request.RequestId++;
	Request.ViewRevision = Service->RuntimeState.Revision + 1;
	TestTrue(TEXT("Stale progress snapshot rejects without execution"), Service->HandleRequest(Request).Code == EPDServiceResultCode::StaleRevision);
	// The same ammunition bundle rule supplies the shop preview and authoritative grant.
	auto* Ammo = NewObject<UPDItemAmmoTrait>(Definitions[0]); Ammo->Caliber=Material; Definitions[0]->Traits.Add(Ammo);
	Definitions[0]->MaxStackSize=60; Definitions[0]->Weight=.01f;
	auto* Magazine = NewObject<UPDItemMagazineTrait>(Definitions[1]); Magazine->Capacity=24; Magazine->Caliber=Material;
	Magazine->StartingAmmoItemId=Product; Definitions[1]->Traits.Add(Magazine); Definitions[1]->MaxStackSize=1;
	Catalog=NewObject<UPDItemCatalog>();
	if(!TestTrue(TEXT("Ammunition catalog initializes"),Catalog->Initialize(Definitions,Error))) {AddError(Error);PDTestWorldUtils::DestroyTestWorld(World);return false;}
	Inventory->SetCatalogOverride(Catalog);
	const auto Purchase=FPDServicePurchaseUnit::Resolve(*Catalog,ProductRow);
	TestEqual(TEXT("One purchase means one compatible magazine"),Purchase.Items,24);
	TestEqual(TEXT("Bundle price preserves the existing per-round price"),Purchase.Price,240);
	State->Container=FPDItemContainer(4,0.f);State->Stash=FPDItemContainer(4,0.f);Service->RuntimeState.Money=5000;
	Request.Service=EPDServiceType::Buy;Request.Quantity=3;
	TestTrue(TEXT("Three ammunition bundles purchase successfully"),Send().IsSuccess());
	TestEqual(TEXT("Three bundles grant 72 actual rounds across stacks"),Inventory->CountByItemId(Product),72);
	TestEqual(TEXT("Only the bundled total is charged"),Service->RuntimeState.Money,int64(4280));
	const auto BundleReceipt=Service->HandleRequest(Request);
	TestTrue(TEXT("Bundle request replay stays successful"),BundleReceipt.IsSuccess());
	TestEqual(TEXT("Replay never duplicates the bundled grant"),Inventory->CountByItemId(Product),72);

	NPCs->AddRow(TEXT("NPC_Supplier"), NPCData);
	auto* Supplier = World->SpawnActor<APDServiceNPC>(FVector(10000, 0, 0), FRotator::ZeroRotator);
	Supplier->SetData(NPCs, TEXT("NPC_Supplier"));
	Supplier->Tags.Add(TEXT("PD.Station.MenuService"));
	auto* Commands = Controller->GetInventoryCommandComponent();
	Commands->RequestOpenStationTrash();
	TestTrue(TEXT("Trash is open before selling a bag item"), Commands->GetOpenedContainer() == Station->GetStationTrash());
	const auto& Stack = Inventory->GetContainer().GetEntries()[0];
	Request.bInventorySale = true;
	Request.NpcId = TEXT("NPC_Supplier");
	Request.Quantity = 1;
	Request.Service = EPDServiceType::Buy;
	TestTrue(TEXT("Inventory route cannot perform a purchase"), Send().Code == EPDServiceResultCode::InvalidRequest);
	Request.Service = EPDServiceType::Sell;
	Request.SourceSlots = {{false, Stack.SlotIndex, 1, Stack.Item.InstanceId}};
	Request.NpcId = TEXT("NPC_Test");
	TestFalse(TEXT("Inventory route cannot substitute another NPC"), Send().IsSuccess());
	Request.NpcId = TEXT("NPC_Supplier");
	TestTrue(TEXT("Inventory sale succeeds without changing the open merchant"), Send().IsSuccess());
	TestEqual(TEXT("Only the selected quantity is removed"), Inventory->CountByItemId(Product), 71);
	TestTrue(TEXT("Sale leaves the trash open"), Commands->GetOpenedContainer() == Station->GetStationTrash());
	TestTrue(TEXT("Sale preserves the previous merchant"), Commands->GetOpenedService() == NPC);
	TestTrue(TEXT("Checking the same inventory sale again returns its receipt"), Service->HandleRequest(Request).IsSuccess());
	TestEqual(TEXT("Checking a receipt does not sell again"), Inventory->CountByItemId(Product), 71);

	Commands->CloseService(NPC);
	TestTrue(TEXT("Stash opens without a merchant screen"), Commands->ServerOpenStash(Station->GetInventoryStashAccess()));
	Inventory->ServerCreateInStash(Product, 2);
	const auto& StashStack = Inventory->GetStash().GetEntries()[0];
	Request.SourceSlots = {{true, StashStack.SlotIndex, 1, StashStack.Item.InstanceId}};
	TestTrue(TEXT("Inventory sale works with no merchant open"), Send().IsSuccess());
	TestTrue(TEXT("Stash sale leaves stash open"), Commands->IsStashOpen());
	TestNull(TEXT("Stash sale never opens a merchant"), Commands->GetOpenedService());

	// AP offers open only through Livia's armored raider report, never through advanced-ammo entitlements.
	UDataTable* LiveItems = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/NPC/DT_ServiceItems.DT_ServiceItems"));
	UDataTable* LiveNPCs = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/NPC/DT_NPCs.DT_NPCs"));
	const UDataTable* LiveQuests = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/NPC/DT_ServiceQuests.DT_ServiceQuests"));
	const auto* APQuest = LiveQuests ? LiveQuests->FindRow<FPDServiceQuestData>(TEXT("Quest_CarcassArmoredRaider"), TEXT("AP unlock quest")) : nullptr;
	TestTrue(TEXT("Livia owns the AP unlock quest"), APQuest && APQuest->NpcId == TEXT("NPC_Supplier"));
	if (!TestNotNull(TEXT("Live shop items"), LiveItems) || !TestNotNull(TEXT("Live NPC data"), LiveNPCs) || !APQuest)
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	TArray<FPrimaryAssetId> ItemAssets;
	auto& Assets = UAssetManager::Get();
	Assets.GetPrimaryAssetIdList(UPDItemDefinition::PrimaryAssetType, ItemAssets);
	Definitions.Reset();
	for (const auto& Id : ItemAssets)
		if (auto* Item = Cast<UPDItemDefinition>(Assets.GetPrimaryAssetPath(Id).TryLoad())) Definitions.Add(Item);
	Catalog = NewObject<UPDItemCatalog>();
	if (!TestTrue(TEXT("Shop catalog initializes"), Catalog->Initialize(Definitions, Error)))
	{
		AddError(Error);
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	State->Container = FPDItemContainer(8, 0.f);
	State->Stash = FPDItemContainer(8, 0.f);
	Inventory->SetCatalogOverride(Catalog);
	Service->ServiceItems = LiveItems;
	Supplier->SetData(LiveNPCs, TEXT("NPC_Supplier"));
	Supplier->SetActorLocation(Body->GetActorLocation());
	TestTrue(TEXT("Livia's shop opens"), Commands->ServerOpenService(Supplier));
	Request.bInventorySale = false;
	struct FOffer
	{
		const TCHAR* Caliber;
		int32 Rounds;
		int32 BundlePrice;
		int32 SellPricePerRound;
	};
	const FOffer Offers[] = {
		{TEXT("Pistol"), 12, 96, 3}, {TEXT("Shotgun"), 6, 144, 10},
		{TEXT("Rifle"), 24, 192, 4}, {TEXT("Sniper"), 4, 192, 19}
	};
	for (const FOffer& Offer : Offers)
	{
		const FName RowName(*FString::Printf(TEXT("Ammo_%s_ArmorPiercing"), Offer.Caliber));
		const auto* Row = LiveItems->FindRow<FPDServiceItemData>(RowName, TEXT("AP shop test"));
		if (!TestNotNull(RowName.ToString(), Row)) continue;
		Request.Service = EPDServiceType::Buy;
		Request.SourceSlots.Reset();
		Request.TargetId = Row->ItemId;
		TestTrue(TEXT("Unreported caliber stays locked in UI"), !Service->IsServiceItemUnlocked(*Row));
		TestEqual(TEXT("Unreported caliber purchase is rejected"), Send().Code, EPDServiceResultCode::Locked);
		const FName AdvancedId(*FString::Printf(TEXT("Item.Id.Ammo.%s.Advanced"), Offer.Caliber));
		Service->RuntimeState.UnlockedItems.AddTag(FGameplayTag::RequestGameplayTag(AdvancedId));
		TestFalse(TEXT("Advanced ammo entitlement alone keeps the AP offer locked"), Service->IsServiceItemUnlocked(*Row));
		TestEqual(TEXT("Advanced-only purchase is still rejected"), Send().Code, EPDServiceResultCode::Locked);
		TestTrue(TEXT("Armored raider report unlocks this caliber"), APQuest->UnlockItems.Contains(Row->ItemId.GetTagName()));
		Service->RuntimeState.UnlockedItems.AddTag(Row->ItemId);
		const FGameplayTag BasicId = FGameplayTag::RequestGameplayTag(*FString::Printf(TEXT("Item.Id.Ammo.%s.Basic"), Offer.Caliber));
		const auto* BasicRow = LiveItems->FindRow<FPDServiceItemData>(*FString::Printf(TEXT("Ammo_%s_Basic"), Offer.Caliber), TEXT("AP shop test"));
		// 2026-12-03: pistol/shotgun basic ammo is open from the start, so their AP has no caliber condition.
		if (BasicRow && BasicRow->bInitiallyUnlocked)
		{
			TestFalse(TEXT("A caliber open from the start adds no AP condition"), Row->RequiredUnlockItemId.IsValid());
		}
		else
		{
			TestEqual(TEXT("AP offer requires its caliber's basic ammo"), Row->RequiredUnlockItemId, BasicId);
			Service->RuntimeState.UnlockedItems.RemoveTag(BasicId);
			TestFalse(TEXT("Quest unlock alone keeps an unopened caliber's AP locked"), Service->IsServiceItemUnlocked(*Row));
			TestEqual(TEXT("AP purchase for an unopened caliber is rejected"), Send().Code, EPDServiceResultCode::Locked);
			Service->RuntimeState.UnlockedItems.AddTag(BasicId);
		}
		TestTrue(TEXT("Quest unlock plus the opened caliber opens the AP offer"), Service->IsServiceItemUnlocked(*Row));
		const int64 Wallet = Service->RuntimeState.Money;
		TestTrue(TEXT("One unlocked AP magazine can be bought from Livia"), Send().IsSuccess());
		TestEqual(TEXT("Matching AP magazine delivered"), Inventory->CountByItemId(Row->ItemId), Offer.Rounds);
		TestEqual(TEXT("Magazine price charged once"), Service->RuntimeState.Money, Wallet - Offer.BundlePrice);
		const auto* PurchasedStack = Inventory->GetContainer().GetEntries().FindByPredicate([Row](const FPDItemContainerEntry& Entry)
		{
			return Entry.Item.ItemId == Row->ItemId;
		});
		if (!TestNotNull(TEXT("Purchased rounds available for resale"), PurchasedStack)) continue;
		Request.Service = EPDServiceType::Sell;
		Request.SourceSlots = {{false, PurchasedStack->SlotIndex, 1, PurchasedStack->Item.InstanceId}};
		TestTrue(TEXT("Livia buys back one round"), Send().IsSuccess());
		TestEqual(TEXT("Sale removes one round"), Inventory->CountByItemId(Row->ItemId), Offer.Rounds - 1);
		TestEqual(TEXT("Sale pays the per-round price"), Service->RuntimeState.Money, Wallet - Offer.BundlePrice + Offer.SellPricePerRound);
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}
#endif
