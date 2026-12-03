#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Character/PDPlayerState.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/Button.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/CanvasPanel.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Trait/PDItemContainerTrait.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventoryScreenWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"
#include "UObject/UnrealType.h"

namespace PDSafePocketTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MaterialId, "Test.SafePocket.Material");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HeavyId, "Test.SafePocket.Heavy");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(WeaponId, "Item.Id.Weapon.TestSafePocket");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BackpackId, "Test.SafePocket.Backpack");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(VestId, "Test.SafePocket.Vest");
	using Location = EPDInventoryLocation;

	struct FFixture
	{
		FWorldContext* Context = nullptr;
		UWorld* World;
		APDPlayerState* Player = PDCharacterTestUtils::SpawnPlayerState(World);
		UPDInventoryComponent* Inventory = Player->GetInventoryComponent();
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		FString Error;

		explicit FFixture(bool bInitializeActors = false)
			: World(bInitializeActors ? PDTestWorldUtils::CreateInitializedTestWorld(Context) : PDTestWorldUtils::CreateTestWorld(Context))
		{
			const auto Definition = [](FGameplayTag Id, int32 Stack, float Weight)
			{
				UPDItemDefinition* Def = NewObject<UPDItemDefinition>();
				Def->ItemId = Id;
				Def->MaxStackSize = Stack;
				Def->Weight = Weight;
				Def->Presentation.StaticMesh = NewObject<UStaticMesh>(Def);
				return Def;
			};
			UPDItemDefinition* Weapon = Definition(WeaponId, 1, 2.0f);
			UPDItemMagazineTrait* Magazine = NewObject<UPDItemMagazineTrait>(Weapon);
			Magazine->Capacity = 12;
			Weapon->Traits.Add(Magazine);
			UPDItemDefinition* Backpack = Definition(BackpackId, 1, 1.0f);
			UPDItemDefinition* Vest = Definition(VestId, 1, 1.0f);
			for (UPDItemDefinition* Gear : {Backpack, Vest})
			{
				UPDItemEquipmentTrait* Equipment = NewObject<UPDItemEquipmentTrait>(Gear);
				Equipment->SlotType = Gear == Backpack ? EPDEquipmentType::Backpack : EPDEquipmentType::BodyArmor;
				Gear->Traits.Add(Equipment);
				UPDItemContainerTrait* Storage = NewObject<UPDItemContainerTrait>(Gear);
				Storage->SlotCapacity = 2;
				Gear->Traits.Add(Storage);
			}
			check(Catalog->Initialize({Definition(MaterialId, 20, 0.5f), Definition(HeavyId, 1, 100.0f), Weapon, Backpack, Vest}, Error));
			Inventory->SetCatalogOverride(Catalog);
		}
		~FFixture() { PDTestWorldUtils::DestroyTestWorld(World); }
		static FPDItemContainerEntry Entry(FGameplayTag Id, int32 Quantity, int32 Slot = 0)
		{
			FPDItemContainerEntry Result;
			Result.SlotIndex = Slot;
			Result.Item = FPDItemInstance::MakeNew(Id, Quantity);
			return Result;
		}
		const FPDItemContainer& Store(Location Where) const
		{
			if (Where == Location::SafePocket) return Inventory->GetSafePocket();
			if (Where == Location::Equipment) return Inventory->GetEquipment();
			if (Where == Location::Stash) return Inventory->GetStash();
			return Inventory->GetContainer();
		}
		FPDInventoryCommand Command(Location From, Location To, int32 Source = 0, int32 Target = 0) const
		{
			FPDInventoryCommand Result;
			Result.Type = EPDInventoryCommandType::TransferSafePocket;
			Result.SourceLocation = From;
			Result.TargetLocation = To;
			Result.SourceSlot = Source;
			Result.TargetSlot = Target;
			if (const FPDItemInstance* Item = Store(From).FindBySlot(Source))
			{
				Result.ExpectedSourceId = Item->InstanceId;
				Result.ExpectedSourceQuantity = Item->Quantity;
			}
			if (const FPDItemInstance* Item = Store(To).FindBySlot(Target)) Result.ExpectedTargetId = Item->InstanceId;
			return Result;
		}
		FPDInventoryCommandResult Transfer(Location From, Location To, int32 Source = 0, int32 Target = 0)
		{
			return Inventory->ServerExecuteSafePocketCommand(Command(From, To, Source, Target));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSafePocketTransfersTest, "PADO.Inventory.SafePocket.TransfersAndLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDSafePocketTransfersTest::RunTest(const FString& Parameters)
{
	using namespace PDSafePocketTests;
	FFixture F;
	TestEqual(TEXT("Every player starts with exactly one safe slot"), F.Inventory->GetSafePocket().GetSlotCapacity(), 1);
	TestTrue(TEXT("Safe pocket has no weight limit"), F.Inventory->GetSafePocket().HasUnlimitedWeight());
	FPDPersonalItemSnapshot Seed;
	Seed.Stash.Add(FFixture::Entry(HeavyId, 1));
	TestTrue(TEXT("Seed heavy item in stash"), F.Inventory->ServerApplySnapshot(Seed, F.Error));
	TestEqual(TEXT("Any item can enter pocket irrespective of carried weight"), F.Transfer(Location::Stash, Location::SafePocket).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Protected heavy item contributes no carried weight"), F.Inventory->GetTotalWeight(), 0.0f);
	const FPDItemInstance Heavy = *F.Inventory->GetSafePocket().FindBySlot(0);
	TestEqual(TEXT("Withdrawal may exceed the carry weight"), F.Transfer(Location::SafePocket, Location::Inventory).Status, EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("Withdrawn item keeps its identity"), F.Inventory->GetContainer().FindBySlot(0) && *F.Inventory->GetContainer().FindBySlot(0) == Heavy);
	TestTrue(TEXT("Exceeding the carry weight slows movement"), F.Inventory->GetCarryWeightSpeedScale() < 1.0f);
	TestEqual(TEXT("Heavy item returns to the pocket"), F.Transfer(Location::Inventory, Location::SafePocket).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Pocketed item no longer slows movement"), F.Inventory->GetCarryWeightSpeedScale(), 1.0f);
	F.Inventory->ServerCreateItem(MaterialId, 3);
	TestEqual(TEXT("Exchange may exceed the carry weight"), F.Transfer(Location::Inventory, Location::SafePocket).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Exchange moves the stack to the pocket"), F.Inventory->GetSafePocket().CountByItemId(MaterialId), 3);
	TestEqual(TEXT("Exchange back restores both sides"), F.Transfer(Location::Inventory, Location::SafePocket).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Exchange back returns the stack"), F.Inventory->CountByItemId(MaterialId), 3);
	TestEqual(TEXT("Pocket can move to stash without carried weight"), F.Transfer(Location::SafePocket, Location::Stash).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Move stack into safe pocket"), F.Transfer(Location::Inventory, Location::SafePocket).Status, EPDInventoryCommandStatus::Applied);
	F.Inventory->ServerCreateItem(MaterialId, 20);
	TestEqual(TEXT("Merge uses the item's stack limit"), F.Transfer(Location::Inventory, Location::SafePocket).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Pocket holds at most item max stack"), F.Inventory->GetSafePocket().CountByItemId(MaterialId), 20);
	TestEqual(TEXT("Merge leaves excess in source"), F.Inventory->CountByItemId(MaterialId), 3);
	TestEqual(TEXT("Full protected stack rejects further merge"), F.Transfer(Location::Inventory, Location::SafePocket).ContainerResult, EPDItemContainerResult::StackFull);
	FPDInventoryCommand Partial = F.Command(Location::SafePocket, Location::Inventory, 0, 1);
	Partial.Quantity = 4;
	TestEqual(TEXT("Split across spaces"), F.Inventory->ServerExecuteSafePocketCommand(Partial).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Split leaves protected remainder"), F.Inventory->GetSafePocket().CountByItemId(MaterialId), 16);
	TestEqual(TEXT("Split is placed in requested slot"), F.Inventory->GetContainer().FindBySlot(1)->Quantity, 4);
	TestTrue(TEXT("Split creates a distinct ID"), F.Inventory->GetContainer().FindBySlot(1)->InstanceId != F.Inventory->GetSafePocket().FindBySlot(0)->InstanceId);
	FPDInventoryCommand Stale = F.Command(Location::Inventory, Location::SafePocket);
	Stale.ExpectedSourceQuantity++;
	TestEqual(TEXT("Stale source rejected"), F.Inventory->ServerExecuteSafePocketCommand(Stale).Status, EPDInventoryCommandStatus::Stale);
	FPDInventoryCommand Swap = F.Command(Location::Inventory, Location::SafePocket, 1, 0);
	Swap.bForceSwap = true;
	const FPDItemInstance BeforeSwap = *F.Inventory->GetSafePocket().FindBySlot(0);
	TestEqual(TEXT("Ctrl swaps same item stacks instead of merging"), F.Inventory->ServerExecuteSafePocketCommand(Swap).Status, EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("Swap preserves instance and quantity"), *F.Inventory->GetContainer().FindBySlot(1) == BeforeSwap);
	FPDPersonalItemSnapshot Full;
	Full.SafePocket.Add(FFixture::Entry(WeaponId, 1));
	for (int32 Slot = 0; Slot < F.Inventory->GetBaseSlotCapacity(); ++Slot) Full.Inventory.Add(FFixture::Entry(MaterialId, 1, Slot));
	TestTrue(TEXT("Seed full inventory"), F.Inventory->ServerApplySnapshot(Full, F.Error));
	TestEqual(TEXT("Automatic withdrawal respects destination slot limit"),
		F.Transfer(Location::SafePocket, Location::Inventory, 0, INDEX_NONE).ContainerResult, EPDItemContainerResult::NotEnoughSlots);
	TestTrue(TEXT("Full destination preserves protected instance"), *F.Inventory->GetSafePocket().FindBySlot(0) == Full.SafePocket[0].Item);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSafePocketPersistenceTest, "PADO.Inventory.SafePocket.PersistenceAndDeath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDSafePocketPersistenceTest::RunTest(const FString& Parameters)
{
	using namespace PDSafePocketTests;
	FFixture F;
	FPDPersonalItemSnapshot Seed;
	Seed.SafePocket.Add(FFixture::Entry(WeaponId, 1));
	Seed.SafePocket[0].Item.LoadedAmmo = 7;
	Seed.Inventory.Add(FFixture::Entry(MaterialId, 3));
	Seed.Equipment.Add(FFixture::Entry(BackpackId, 1, UPDInventoryComponent::BackpackSlot));
	Seed.Equipment.Add(FFixture::Entry(VestId, 1, UPDInventoryComponent::BodyArmorSlot));
	TestTrue(TEXT("Weapon with per-instance ammo can be protected"), F.Inventory->ServerApplySnapshot(Seed, F.Error));
	const FPDItemInstance Protected = Seed.SafePocket[0].Item;
	FPDPersonalItemSnapshot ChangedGear = F.Inventory->MakeSnapshot();
	ChangedGear.Equipment.Reset();
	TestTrue(TEXT("Removing backpack and vest preserves pocket"), F.Inventory->ServerApplySnapshot(ChangedGear, F.Error));
	TestTrue(TEXT("Gear changes preserve identity and ammo"), *F.Inventory->GetSafePocket().FindBySlot(0) == Protected);
	AActor* CorpseActor = F.World->SpawnActor<AActor>();
	UPDLootContainerComponent* Corpse = NewObject<UPDLootContainerComponent>(CorpseActor);
	CorpseActor->AddInstanceComponent(Corpse);
	Corpse->RegisterComponent();
	Corpse->SetCatalogOverride(F.Catalog);
	TestEqual(TEXT("Death moves carried items to corpse"), F.Inventory->ServerMoveAllIntoContainer(*Corpse), 1);
	TestNull(TEXT("Protected item never appears in corpse"), Corpse->GetContainer().FindByInstanceId(Protected.InstanceId));
	TestTrue(TEXT("Protected contents remain on player"), *F.Inventory->GetSafePocket().FindBySlot(0) == Protected);
	const FPDPersonalItemSnapshot Failed = UPDProfileSubsystem::MakeFailedRaidSnapshot(F.Inventory->MakeSnapshot());
	TestTrue(TEXT("Failure keeps current protected contents"), Failed.SafePocket.Num() == 1 && Failed.SafePocket[0].Item == Protected);
	TestTrue(TEXT("Failed raid can restore protected item"), F.Inventory->ServerApplySnapshot(Failed, F.Error));
	APDPlayerState* OtherPlayer = PDCharacterTestUtils::SpawnPlayerState(F.World);
	UPDInventoryComponent* Other = OtherPlayer->GetInventoryComponent();
	Other->SetCatalogOverride(F.Catalog);
	TestTrue(TEXT("Other player has independent empty pocket"), Other->GetSafePocket().IsEmpty());
	TestTrue(TEXT("New player state restores protected ID and ammo"), Other->ServerApplySnapshot(Failed, F.Error));
	TestTrue(TEXT("Restored snapshot matches"), *Other->GetSafePocket().FindBySlot(0) == Protected);
	FPDPersonalItemSnapshot Invalid = Failed;
	Invalid.SafePocket.Add(FFixture::Entry(MaterialId, 1, 1));
	TestFalse(TEXT("Second safe slot is rejected"), F.Inventory->ServerApplySnapshot(Invalid, F.Error));
	Invalid = Failed;
	Invalid.Stash.Add(Invalid.SafePocket[0]);
	TestFalse(TEXT("Cross-space duplicate identity is rejected"), F.Inventory->ServerApplySnapshot(Invalid, F.Error));
	Invalid = Failed;
	Invalid.SafePocket[0].Item.Quantity = 2;
	TestFalse(TEXT("Invalid protected item stack is rejected"), F.Inventory->ServerApplySnapshot(Invalid, F.Error));
	for (int32 Version : {1, 2})
	{
		FPDPersonalItemSnapshot Legacy;
		Legacy.Version = Version;
		TestTrue(TEXT("Legacy snapshots remain supported"), F.Inventory->ServerApplySnapshot(Legacy, F.Error));
		TestTrue(TEXT("Legacy restores empty pocket"), F.Inventory->GetSafePocket().IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSafePocketEquipmentAndLootTest, "PADO.Inventory.SafePocket.EquipmentAndLoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDSafePocketEquipmentAndLootTest::RunTest(const FString& Parameters)
{
	using namespace PDSafePocketTests;
	FFixture F;
	FPDPersonalItemSnapshot Seed;
	Seed.SafePocket.Add(FFixture::Entry(WeaponId, 1));
	Seed.SafePocket[0].Item.LoadedAmmo = 9;
	Seed.Equipment.Add(FFixture::Entry(WeaponId, 1));
	Seed.Equipment[0].Item.LoadedAmmo = 2;
	TestTrue(TEXT("Seed two distinct weapons"), F.Inventory->ServerApplySnapshot(Seed, F.Error));
	TestEqual(TEXT("Swap pocket and equipped weapons"), F.Transfer(Location::SafePocket, Location::Equipment).Status, EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("Equipped weapon retains ammo and ID"), *F.Inventory->GetEquipment().FindBySlot(0) == Seed.SafePocket[0].Item);
	TestTrue(TEXT("Former equipment is now protected"), *F.Inventory->GetSafePocket().FindBySlot(0) == Seed.Equipment[0].Item);
	AActor* Actor = F.World->SpawnActor<AActor>();
	UPDLootContainerComponent* Loot = NewObject<UPDLootContainerComponent>(Actor);
	Actor->AddInstanceComponent(Loot);
	Loot->RegisterComponent();
	Loot->SetCatalogOverride(F.Catalog);
	FPDItemContainer LootState(2, FPDItemContainer::UnlimitedWeight);
	LootState.TryAddAll(FPDItemInstance::MakeNew(MaterialId, 3), *F.Catalog);
	Loot->ServerCommitContainer(MoveTemp(LootState));
	FPDInventoryCommand Command = F.Command(Location::SafePocket, Location::LootContainer);
	Command.ExpectedTargetId = Loot->GetContainer().FindBySlot(0)->InstanceId;
	TestEqual(TEXT("Hidden loot cannot be acquired by swapping"), F.Inventory->ServerExecuteSafePocketCommand(Command, Loot).Status, EPDInventoryCommandStatus::NotAllowed);
	Loot->ServerRevealItemKindFor(F.Player, MaterialId);
	TestEqual(TEXT("Revealed loot can exchange directly with pocket"), F.Inventory->ServerExecuteSafePocketCommand(Command, Loot).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Pocket receives loot"), F.Inventory->GetSafePocket().CountByItemId(MaterialId), 3);
	TestNotNull(TEXT("Loot receives protected weapon"), Loot->GetContainer().FindByInstanceId(Seed.Equipment[0].Item.InstanceId));
	FPDInventoryCommand Invalid = F.Command(Location::Inventory, Location::Stash);
	TestEqual(TEXT("Dedicated command cannot bypass normal inventory routes"), F.Inventory->ServerExecuteSafePocketCommand(Invalid).Status, EPDInventoryCommandStatus::NotAllowed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSafePocketUITest, "PADO.UI.Inventory.SafePocketComposition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDSafePocketUITest::RunTest(const FString& Parameters)
{
	using namespace PDSafePocketTests;
	FFixture F(true);
	FPDPersonalItemSnapshot Seed;
	Seed.SafePocket.Add(FFixture::Entry(MaterialId, 6));
	TestTrue(TEXT("Seed protected item"), F.Inventory->ServerApplySnapshot(Seed, F.Error));
	APlayerController* PC = F.World->SpawnActor<APlayerController>();
	ULocalPlayer* Local = NewObject<ULocalPlayer>(GEngine);
	Local->PlayerController = PC;
	PC->Player = Local;
	const TSubclassOf<UPDInventoryScreenWidget> ScreenClass = LoadClass<UPDInventoryScreenWidget>(nullptr,
		TEXT("/Game/PADO/UI/Inventory/WBP_InventoryScreen.WBP_InventoryScreen_C"));
	if (!TestNotNull(TEXT("Actual inventory screen class"), ScreenClass.Get())) return false;
	UPDInventoryScreenWidget* Screen = CreateWidget<UPDInventoryScreenWidget>(PC, ScreenClass);
	if (!TestNotNull(TEXT("Actual inventory screen"), Screen)) return false;
	TSet<UUserWidget*> Visited;
	TFunction<void(UUserWidget*)> CheckAuthoredRoots = [&](UUserWidget* Widget)
	{
		if (!Widget || Visited.Contains(Widget)) return;
		Visited.Add(Widget);
		if (const auto* Class = Cast<UWidgetBlueprintGeneratedClass>(Widget->GetClass()))
		{
			const UWidgetTree* Template = Class->GetWidgetTreeArchetype();
			if (Template && Template->RootWidget && Widget->WidgetTree && Widget->WidgetTree->RootWidget)
			{
				UWidget* AuthoredRoot = Widget->WidgetTree->RootWidget;
				// CommonUI wraps authored content in its internal input button at runtime.
				if (Widget->IsA<UCommonButtonBase>())
					if (const auto* InputButton = Cast<UButton>(AuthoredRoot)) AuthoredRoot = InputButton->GetContent();
				if (TestNotNull(TEXT("Authored content remains attached"), AuthoredRoot))
				{
					TestEqual(TEXT("Inventory keeps the authored UMG root name"), AuthoredRoot->GetFName(), Template->RootWidget->GetFName());
					TestTrue(TEXT("Inventory keeps the authored UMG root class"), AuthoredRoot->GetClass() == Template->RootWidget->GetClass());
				}
			}
		}
		if (Widget->WidgetTree) Widget->WidgetTree->ForEachWidget([&](UWidget* Child)
		{
			if (UUserWidget* Nested = Cast<UUserWidget>(Child)) CheckAuthoredRoots(Nested);
		});
	};
	CheckAuthoredRoots(Screen);
	const FObjectProperty* GridProperty = FindFProperty<FObjectProperty>(UPDInventoryScreenWidget::StaticClass(), TEXT("SafePocketGrid"));
	UPDInventorySlotGridWidget* Grid = GridProperty ? Cast<UPDInventorySlotGridWidget>(GridProperty->GetObjectPropertyValue_InContainer(Screen)) : nullptr;
	if (!TestNotNull(TEXT("Actual screen creates separate safe pocket grid"), Grid)) return false;
	Grid->RefreshSafePocket(*F.Inventory, 80.0f);
	TestEqual(TEXT("Protected grid has exactly one column"), Grid->GetColumns(), 1);
	const UCanvasPanel* Cells = Cast<UCanvasPanel>(Grid->WidgetTree->FindWidget(TEXT("Canvas_Cells")));
	TestTrue(TEXT("Protected grid has exactly one cell"), Cells && Cells->GetChildrenCount() == 1);
	const UCanvasPanel* Items = Cast<UCanvasPanel>(Grid->WidgetTree->FindWidget(TEXT("Canvas_Items")));
	int32 Tiles = 0;
	if (Items)
	{
		for (UWidget* Child : Items->GetAllChildren())
		{
			if (const UPDInventoryItemWidget* Tile = Cast<UPDInventoryItemWidget>(Child))
			{
				++Tiles;
				TestTrue(TEXT("Protected tile preserves item identity"), Tile->GetItem() == Seed.SafePocket[0].Item);
			}
		}
	}
	TestEqual(TEXT("Only protected contents are displayed"), Tiles, 1);
	return true;
}

#endif
