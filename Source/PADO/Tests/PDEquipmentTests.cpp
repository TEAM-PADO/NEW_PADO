#include "PADO/Tests/PDEquipmentTestTypes.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"

UPDEquipmentTestPassive::UPDEquipmentTestPassive()
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}
void UPDEquipmentTestPassive::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	// Remain active until the exact equipment instance revokes this spec.
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}
UPDEquipmentTestEffect::UPDEquipmentTestEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	FGameplayModifierInfo& Mod = Modifiers.AddDefaulted_GetRef();
	Mod.Attribute = UPDMovementAttributeSet::GetMoveSpeedAttribute();
	Mod.ModifierOp = EGameplayModOp::Additive;
	Mod.ModifierMagnitude = FScalableFloat(10.0f);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemContainerTrait.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "UI/Inventory/PDEquipmentPanelWidget.h"
#include "UI/Inventory/PDEquipmentSlotWidget.h"
#include "UI/Inventory/PDInventoryItemWidget.h"
#include "UI/Inventory/PDInventorySlotGridWidget.h"
#include "UI/Inventory/PDInventoryUISettings.h"

namespace PDEquipmentTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HelmetId, "Item.Id.Test.Equipment.Helmet");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(VestId, "Item.Id.Test.Equipment.Vest");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BagId, "Item.Id.Test.Equipment.Backpack");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(WeaponId, "Item.Id.Weapon.EquipmentTest");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(CargoId, "Item.Id.Test.Equipment.Cargo");
	UPDItemDefinition* Definition(FGameplayTag Id, EPDEquipmentType Type)
	{
		UPDItemDefinition* Def = NewObject<UPDItemDefinition>();
		Def->ItemId = Id;
		Def->Weight = 1.0f;
		Def->Presentation.StaticMesh = NewObject<UStaticMesh>(Def);
		if (Type != EPDEquipmentType::None)
		{
			UPDItemEquipmentTrait* Trait = NewObject<UPDItemEquipmentTrait>(Def);
			Trait->SlotType = Type;
			Def->Traits.Add(Trait);
		}
		return Def;
	}
	void Stat(UPDItemDefinition* Def, FGameplayAttribute Attribute, float Value, EGameplayModOp::Type Op = EGameplayModOp::Additive)
	{
		UPDItemEquipmentTrait* Trait = const_cast<UPDItemEquipmentTrait*>(Def->FindTrait<UPDItemEquipmentTrait>());
		FPDEquipmentStatModifier& Mod = Trait->StatModifiers.AddDefaulted_GetRef();
		Mod.Attribute = Attribute;
		Mod.Operation = Op;
		Mod.Magnitude = Value;
	}
	struct FFixture
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
		UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Body);
		UPDAbilitySystemComponent* ASC = Body->GetPDAbilitySystemComponent();
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		UPDItemDefinition* Helmet = Definition(HelmetId, EPDEquipmentType::Headwear);
		UPDItemDefinition* Vest = Definition(VestId, EPDEquipmentType::BodyArmor);
		UPDItemDefinition* Bag = Definition(BagId, EPDEquipmentType::Backpack);
		FString Error;
		FFixture(float MaxHealthBonus = 25.0f)
		{
			Stat(Helmet, UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealthBonus);
			Stat(Helmet, UPDCombatAttributeSet::GetDefenseAttribute(), 5.0f);
			Stat(Vest, UPDCombatAttributeSet::GetDefenseAttribute(), 10.0f);
			UPDItemEquipmentTrait* HelmetTrait = const_cast<UPDItemEquipmentTrait*>(Helmet->FindTrait<UPDItemEquipmentTrait>());
			HelmetTrait->PassiveAbilities.Add(UPDEquipmentTestPassive::StaticClass());
			HelmetTrait->EquippedEffects.AddDefaulted_GetRef().EffectClass = UPDEquipmentTestEffect::StaticClass();
			UPDItemContainerTrait* Container = NewObject<UPDItemContainerTrait>(Bag);
			Container->SlotCapacity = 4;
			Container->AdditionalMaxWeight = 10.0f;
			Bag->Traits.Add(Container);
			check(Catalog->Initialize({ Helmet, Vest, Bag, Definition(WeaponId, EPDEquipmentType::Weapon), Definition(CargoId, EPDEquipmentType::None) }, Error));
			Inventory->SetCatalogOverride(Catalog);
		}
		~FFixture() { PDTestWorldUtils::DestroyTestWorld(World); }
		int32 Add(FGameplayTag Id)
		{
			FPDItemInstance Item = FPDItemInstance::MakeNew(Id, 1);
			check(Inventory->ServerAddItem(Item) == EPDItemContainerResult::Success);
			int32 Slot = INDEX_NONE;
			Inventory->GetContainer().FindByInstanceId(Item.InstanceId, &Slot);
			return Slot;
		}
		FPDInventoryCommandResult Equip(int32 From, int32 To)
		{
			FPDInventoryCommand Command;
			Command.Type = EPDInventoryCommandType::Equip;
			Command.SourceSlot = From;
			const FPDItemInstance* Item = Inventory->GetContainer().FindBySlot(From);
			Command.ExpectedSourceId = Item->InstanceId;
			Command.ExpectedSourceQuantity = Item->Quantity;
			Command.TargetSlot = To;
			FPDItemInstance Target;
			if (Inventory->GetEquippedItem(To, Target)) Command.ExpectedTargetId = Target.InstanceId;
			return Inventory->ServerExecuteCommand(Command);
		}
		FPDInventoryCommand FromEquipment(EPDInventoryCommandType Type, int32 From)
		{
			FPDInventoryCommand Command;
			Command.Type = Type;
			Command.SourceSlot = From;
			const FPDItemInstance* Item = Inventory->GetEquipment().FindBySlot(From);
			Command.ExpectedSourceId = Item->InstanceId;
			Command.ExpectedSourceQuantity = Item->Quantity;
			return Command;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentStatsTest, "PADO.Inventory.Equipment.CommonStatsAndPassives",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentStatsTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	const int32 HelmetSlot = F.Add(HelmetId);
	TestEqual(TEXT("Wrong equipment category rejected"), F.Equip(HelmetSlot, 0).Status, EPDInventoryCommandStatus::Rejected);
	TestEqual(TEXT("Helmet equipped"), F.Equip(HelmetSlot, 2).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Wearable does not select the hand"), F.Inventory->GetSelectedEquipmentSlot(), INDEX_NONE);
	TestFalse(TEXT("Wearable cannot be drawn through selection RPC"), F.Inventory->ServerSelectEquipmentSlot(2));
	TestEqual(TEXT("MaxHealth bonus applies"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetMaxHealthAttribute()), 125.0f);
	TestEqual(TEXT("Helmet defense applies"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetDefenseAttribute()), 5.0f);
	FGameplayAbilitySpecHandle PassiveHandle;
	for (const FGameplayAbilitySpec& Spec : F.ASC->GetActivatableAbilities())
	{
		if (Spec.Ability->GetClass() == UPDEquipmentTestPassive::StaticClass())
		{
			PassiveHandle = Spec.Handle;
			FPDItemInstance SourceItem;
			TestTrue(TEXT("Passive resolves its exact source instance"), F.Inventory->GetEquipmentItemForAbility(Spec.GetPrimaryInstance(), SourceItem));
			TestEqual(TEXT("Passive source is the equipped helmet"), SourceItem.ItemId, FGameplayTag(HelmetId));
		}
	}
	const int32 Effects = F.ASC->GetActiveEffects(FGameplayEffectQuery()).Num();
	const int32 Abilities = F.ASC->GetActivatableAbilities().Num();
	F.Inventory->RefreshEquipmentEffects();
	F.Add(CargoId);
	TestEqual(TEXT("Unrelated changes do not duplicate effects"), F.ASC->GetActiveEffects(FGameplayEffectQuery()).Num(), Effects);
	TestEqual(TEXT("Unrelated changes do not duplicate passives"), F.ASC->GetActivatableAbilities().Num(), Abilities);
	F.ASC->CancelAbilityHandle(PassiveHandle);
	F.Add(CargoId);
	const FGameplayAbilitySpec* EndedPassive = F.ASC->FindAbilitySpecFromHandle(PassiveHandle);
	TestTrue(TEXT("Ended passive keeps its original grant without restarting on cargo changes"), EndedPassive && !EndedPassive->IsActive());
	TestEqual(TEXT("Vest equipped through same operation"), F.Equip(F.Add(VestId), 3).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Equipment defense sums"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetDefenseAttribute()), 15.0f);
	ATPSCharacterBase* Attacker = PDCharacterTestUtils::SpawnPlayerCharacter(F.World, FVector(500, 0, 0));
	UPDGE_Damage::ApplyDamage(*Attacker->GetAbilitySystemComponent(), *F.ASC, 20.0f, Attacker);
	TestEqual(TEXT("Defense changes real damage"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 95.0f);
	Cast<APDPlayerState>(F.Inventory->GetOwner())->ResetForRespawn();
	bool bPassiveRestarted = false;
	for (const FGameplayAbilitySpec& Spec : F.ASC->GetActivatableAbilities())
	{
		if (Spec.Ability->GetClass() == UPDEquipmentTestPassive::StaticClass()) bPassiveRestarted |= Spec.IsActive();
	}
	TestTrue(TEXT("Lifecycle reset restarts the equipped passive"), bPassiveRestarted);
	TestEqual(TEXT("Unequip removes only the helmet"), F.Inventory->ServerExecuteCommand(F.FromEquipment(EPDInventoryCommandType::Unequip, 2)).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Vest bonus remains"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetDefenseAttribute()), 10.0f);
	TestEqual(TEXT("Helmet passive revoked"), F.ASC->GetActivatableAbilities().Num(), Abilities - 1);
	TestEqual(TEXT("Helmet direct effect removed"), F.ASC->GetNumericAttribute(UPDMovementAttributeSet::GetMoveSpeedAttribute()), 500.0f);
	Cast<APDPlayerState>(F.Inventory->GetOwner())->ResetForRespawn();
	TestEqual(TEXT("Remaining equipment restored after effect reset"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetDefenseAttribute()), 10.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentHealthTest, "PADO.Inventory.Equipment.StatReplacementPreservesHealth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentHealthTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F(-25.0f);
	F.Equip(F.Add(HelmetId), 2);
	TestEqual(TEXT("Reduced max health clamps once"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 75.0f);
	F.Equip(F.Add(VestId), 3);
	TestEqual(TEXT("Unrelated stat replacement does not lose health"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 75.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentContainerTest, "PADO.Inventory.Equipment.WornContainerAndRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentContainerTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	TestEqual(TEXT("Backpack equips"), F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Base storage preserved"), F.Inventory->GetBaseSlotCapacity(), 8);
	TestEqual(TEXT("Additional backpack section"), F.Inventory->GetBackpackSlotCapacity(), 4);
	TestEqual(TEXT("Combined carry limit"), F.Inventory->GetMaxWeight(), 30.0f);
	for (int32 Index = 0; Index < 9; ++Index) F.Add(CargoId);
	TestFalse(TEXT("Backpack holds overflow item"), F.Inventory->IsBackpackEmpty());
	const FPDPersonalItemSnapshot Snapshot = F.Inventory->MakeSnapshot();
	TestTrue(TEXT("Expanded snapshot valid"), F.Inventory->ValidateSnapshot(Snapshot, F.Error));
	const int32 Revision = F.Inventory->GetRevision();
	const FPDInventoryCommand Remove = F.FromEquipment(EPDInventoryCommandType::Unequip, UPDInventoryComponent::BackpackSlot);
	TestEqual(TEXT("Filled backpack cannot be removed"), F.Inventory->ServerExecuteCommand(Remove).ContainerResult, EPDItemContainerResult::ContainerNotEmpty);
	TestEqual(TEXT("Rejected removal preserves revision"), F.Inventory->GetRevision(), Revision);
	TestEqual(TEXT("Filled backpack cannot enter stash"), F.Inventory->ServerExecuteStashCommand(F.FromEquipment(EPDInventoryCommandType::PutEquipmentIntoStash, UPDInventoryComponent::BackpackSlot)).ContainerResult, EPDItemContainerResult::ContainerNotEmpty);
	int32 Drops = 0;
	const FPDInventoryDropHandler Drop = FPDInventoryDropHandler::CreateLambda([&Drops](const FPDItemInstance&) { ++Drops; return true; });
	TestEqual(TEXT("Filled backpack cannot be dropped"), F.Inventory->ServerExecuteCommand(F.FromEquipment(EPDInventoryCommandType::DropEquipment, UPDInventoryComponent::BackpackSlot), Drop).ContainerResult, EPDItemContainerResult::ContainerNotEmpty);
	TestEqual(TEXT("Rejected drop creates no world item"), Drops, 0);
	ATPSCharacterBase* Other = PDCharacterTestUtils::SpawnPlayerCharacter(F.World, FVector(500, 0, 0));
	UPDInventoryComponent* Restored = UPDInventoryComponent::FindForPawn(Other);
	Restored->SetCatalogOverride(F.Catalog);
	TestTrue(TEXT("Fresh PlayerState restores expanded inventory"), Restored->ServerApplySnapshot(Snapshot, F.Error));
	TestEqual(TEXT("Stored GUID in added section preserved"), Restored->GetContainer().FindBySlot(8)->InstanceId, F.Inventory->GetContainer().FindBySlot(8)->InstanceId);
	TestEqual(TEXT("Restored capacity derives from equipped bag"), Restored->GetSlotCapacity(), 12);
	FPDPersonalItemSnapshot Bad = Snapshot;
	Bad.Equipment[0].SlotIndex = 2;
	TestFalse(TEXT("Wrong equipment category rejected on restore"), Restored->ServerApplySnapshot(Bad, F.Error));
	FPDItemInstance Removed;
	F.Inventory->ServerRemoveFromSlot(8, 1, Removed);
	F.Inventory->ServerRemoveFromSlot(0, 1, Removed);
	TestEqual(TEXT("Empty backpack can be removed"), F.Inventory->ServerExecuteCommand(Remove).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Additional section closes"), F.Inventory->GetBackpackSlotCapacity(), 0);
	TestEqual(TEXT("Base weight restored"), F.Inventory->GetMaxWeight(), 20.0f);
	FPDPersonalItemSnapshot Legacy;
	Legacy.Version = 1;
	TestTrue(TEXT("Legacy weapon-only snapshot accepted"), Restored->ServerApplySnapshot(Legacy, F.Error));
	TestEqual(TEXT("New snapshots use v2"), Restored->MakeSnapshot().Version, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentDeathTest, "PADO.Inventory.Equipment.CorpseTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentDeathTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
	F.Equip(F.Add(HelmetId), 2);
	for (int32 Index = 0; Index < 9; ++Index) F.Add(CargoId);
	AActor* Corpse = F.World->SpawnActor<AActor>();
	UPDLootContainerComponent* Loot = NewObject<UPDLootContainerComponent>(Corpse);
	Corpse->AddInstanceComponent(Loot);
	Loot->RegisterComponent();
	Loot->SetCatalogOverride(F.Catalog);
	TestEqual(TEXT("Worn equipment and added-section contents transferred together"), F.Inventory->ServerMoveAllIntoContainer(*Loot), 11);
	TestTrue(TEXT("Inventory emptied"), F.Inventory->GetContainer().IsEmpty());
	TestTrue(TEXT("Equipment emptied"), F.Inventory->GetEquipment().IsEmpty());
	TestEqual(TEXT("Backpack section deactivated"), F.Inventory->GetBackpackSlotCapacity(), 0);
	TestEqual(TEXT("Equipment effects removed"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetDefenseAttribute()), 0.0f);
	TestEqual(TEXT("Loot preserves all instances"), Loot->GetContainer().GetUsedSlotCount(), 11);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDEquipmentGridTest, "PADO.UI.Inventory.EquipmentAndBackpackComposition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDEquipmentGridTest::RunTest(const FString& Parameters)
{
	using namespace PDEquipmentTests;
	FFixture F;
	F.Equip(F.Add(BagId), UPDInventoryComponent::BackpackSlot);
	for (int32 Index = 0; Index < 9; ++Index) F.Add(CargoId);
	APlayerController* PC = F.World->SpawnActor<APlayerController>();
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	LocalPlayer->PlayerController = PC;
	PC->Player = LocalPlayer;
	const TSubclassOf<UPDEquipmentPanelWidget> PanelClass = LoadClass<UPDEquipmentPanelWidget>(nullptr,
		TEXT("/Game/PADO/UI/Inventory/WBP_EquipmentPanel.WBP_EquipmentPanel_C"));
	if (!TestNotNull(TEXT("Actual equipment panel loads"), PanelClass.Get())) return false;
	UPDEquipmentPanelWidget* Panel = CreateWidget<UPDEquipmentPanelWidget>(PC, PanelClass);
	if (!TestNotNull(TEXT("Equipment panel initializes"), Panel)) return false;
	const TSharedRef<SWidget> PanelSlate = Panel->TakeWidget();
	const TCHAR* SlotNames[] = { TEXT("Slot_PrimaryWeapon"), TEXT("Slot_SecondaryWeapon"), TEXT("Slot_Headwear"),
		TEXT("Slot_UpperBody"), TEXT("Slot_Backpack") };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(SlotNames); ++Index)
	{
		UPDEquipmentSlotWidget* WearSlot = Cast<UPDEquipmentSlotWidget>(Panel->WidgetTree->FindWidget(SlotNames[Index]));
		if (TestNotNull(SlotNames[Index], WearSlot))
		{
			TestEqual(TEXT("Actual widget configured with its stable equipment index"), WearSlot->GetEquipmentSlot(), Index);
			TestTrue(TEXT("Equipment slot visible"), WearSlot->IsVisible());
		}
	}
	TestNull(TEXT("Unplanned lower-body slot removed from the actual widget tree"), Panel->WidgetTree->FindWidget(TEXT("Slot_LowerBody")));
	TestNull(TEXT("Unplanned footwear slot removed from the actual widget tree"), Panel->WidgetTree->FindWidget(TEXT("Slot_FootWear")));
	TestEqual(TEXT("Equipment storage has exactly five slots"), F.Inventory->GetEquipment().GetSlotCapacity(), 5);
	TestEqual(TEXT("Removed slot indices have no equipment category"), UPDInventoryComponent::GetEquipmentSlotType(5), EPDEquipmentType::None);
	const TSubclassOf<UPDInventorySlotGridWidget> GridClass = GetDefault<UPDInventoryUISettings>()->SlotGridWidgetClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Configured grid class loads"), GridClass.Get())) return false;
	UPDInventorySlotGridWidget* BaseGrid = CreateWidget<UPDInventorySlotGridWidget>(PC, GridClass);
	UPDInventorySlotGridWidget* BackpackGrid = CreateWidget<UPDInventorySlotGridWidget>(PC, GridClass);
	BaseGrid->Refresh(*F.Inventory, 80.0f);
	BackpackGrid->Refresh(*F.Inventory, 80.0f, true);
	auto CountTiles = [](UPDInventorySlotGridWidget* Grid)
	{
		int32 Count = 0;
		const UCanvasPanel* Canvas = CastChecked<UCanvasPanel>(Grid->WidgetTree->FindWidget(TEXT("Canvas_Items")));
		for (UWidget* Child : Canvas->GetAllChildren()) Count += Cast<UPDInventoryItemWidget>(Child) ? 1 : 0;
		return Count;
	};
	TestEqual(TEXT("Base section contains only its eight entries"), CountTiles(BaseGrid), 8);
	TestEqual(TEXT("Backpack section contains only the added-range entry"), CountTiles(BackpackGrid), 1);
	const UCanvasPanel* Canvas = CastChecked<UCanvasPanel>(BackpackGrid->WidgetTree->FindWidget(TEXT("Canvas_Items")));
	for (UWidget* Child : Canvas->GetAllChildren())
	{
		if (const UPDInventoryItemWidget* Tile = Cast<UPDInventoryItemWidget>(Child))
		{
			TestEqual(TEXT("Backpack tile retains the global RPC slot index"), Tile->GetSlotIndex(), 8);
			TestEqual(TEXT("Backpack tile begins at its own grid origin"), CastChecked<UCanvasPanelSlot>(Tile->Slot)->GetPosition(), FVector2D::ZeroVector);
		}
	}
	return true;
}
#endif
