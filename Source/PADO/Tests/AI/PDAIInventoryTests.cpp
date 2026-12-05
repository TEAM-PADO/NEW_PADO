#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "AIController.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentComponent.h"
#include "AI/RangedEnemy/Equipment/PDAIEquipmentPreset.h"
#include "AI/RangedEnemy/Equipment/PDAIAmmoSupplyPolicy.h"
#include "AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "AbilitySystem/Fragment/PDRestoreHealthFragment.h"
#include "AbilitySystem/Targeting/PDSelfTargeting.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "Character/PDHealthComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Fragment/PDConsumeInventoryItemFragment.h"
#include "Item/Fragment/PDConsumeMagazineAmmoFragment.h"
#include "Item/Trait/PDItemEquipmentTrait.h"
#include "Item/Trait/PDItemContainerTrait.h"
#include "Item/Trait/PDItemQuickslotTrait.h"
#include "Item/Trait/PDItemAmmoTrait.h"
#include "Tests/PDEquipmentTestTypes.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDItemTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace PDAIInventoryTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HelmetId, "Item.Id.Test.AIInventory.Helmet");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(WeaponId, "Item.Id.Weapon.Test.AIInventory.Rifle");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SecondaryWeaponId, "Item.Id.Weapon.Test.AIInventory.Secondary");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AmmoId, "Item.Id.Ammo.Test.AIInventory");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HealId, "Item.Id.Consumable.Test.AIInventory");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Caliber, "Item.Caliber.Test.AIInventory");
	UPDItemDefinition* MakeDefinition(FGameplayTag Id)
	{
		UPDItemDefinition* Definition = NewObject<UPDItemDefinition>();
		Definition->ItemId = Id;
		Definition->Weight = 0.1f;
		Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
		Definition->Presentation.bSimulatePhysicsInWorld = false;
		return Definition;
	}
	struct FFixture
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		APDRangedEnemy* Body = World->SpawnActor<APDRangedEnemy>();
		UPDInventoryComponent* Inventory = Body->GetInventoryComponent();
		UPDAbilitySystemComponent* ASC = nullptr;
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		UPDItemDefinition* Helmet = MakeDefinition(HelmetId);
		UPDItemDefinition* Weapon = MakeDefinition(WeaponId);
		UPDItemDefinition* Ammo = MakeDefinition(AmmoId);
		UPDItemDefinition* Heal = MakeDefinition(HealId);
		bool bReady = false;
		FString Error;
		FFixture()
		{
			UPDItemEquipmentTrait* Equipment = NewObject<UPDItemEquipmentTrait>(Helmet);
			Equipment->SlotType = EPDEquipmentType::Headwear;
			Equipment->PassiveAbilities.Add(UPDEquipmentTestPassive::StaticClass());
			Equipment->EquippedEffects.AddDefaulted_GetRef().EffectClass = UPDEquipmentTestEffect::StaticClass();
			FPDEquipmentStatModifier& Stat = Equipment->StatModifiers.AddDefaulted_GetRef();
			Stat.Attribute = UPDCombatAttributeSet::GetHeadArmorGradeAttribute();
			Stat.Magnitude = 2.0f;
			Helmet->Traits.Add(Equipment);
			UPDItemMagazineTrait* Magazine = NewObject<UPDItemMagazineTrait>(Weapon);
			Magazine->Capacity = 3;
			Magazine->Caliber = Caliber;
			Magazine->StartingAmmoItemId = AmmoId;
			Weapon->Traits.Add(Magazine);
			UPDFireActionDefinition* Fire = NewObject<UPDFireActionDefinition>(Weapon);
			Fire->FireMode = EPDFireMode::SemiAutomatic;
			Fire->ActionTargeting = NewObject<UPDSelfTargeting>(Fire);
			FPDActionHookStruct& Shot = Fire->ActionHooks.AddDefaulted_GetRef();
			Shot.HookTag = TAG_PD_ActionHook_OnExecuteStart;
			Shot.Fragments.Add(NewObject<UPDConsumeMagazineAmmoFragment>(Fire));
			Weapon->UseAction = Fire;
			Ammo->MaxStackSize = 100;
			UPDItemAmmoTrait* AmmoTrait = NewObject<UPDItemAmmoTrait>(Ammo);
			AmmoTrait->Caliber = Caliber;
			Ammo->Traits.Add(AmmoTrait);
			Heal->MaxStackSize = 10;
			Heal->Traits.Add(NewObject<UPDItemQuickslotTrait>(Heal));
			UPDTimedActionDefinition* Use = NewObject<UPDTimedActionDefinition>(Heal);
			Use->Duration = 0.1f;
			Use->ActionTargeting = NewObject<UPDSelfTargeting>(Use);
			FPDActionHookStruct& Execute = Use->ActionHooks.AddDefaulted_GetRef();
			Execute.HookTag = TAG_PD_ActionHook_OnExecute;
			UPDRestoreHealthFragment* Restore = NewObject<UPDRestoreHealthFragment>(Use);
			Restore->Amount = 20.0f;
			Restore->bRequired = true;
			Execute.Fragments.Add(Restore);
			FPDActionHookStruct& Complete = Use->ActionHooks.AddDefaulted_GetRef();
			Complete.HookTag = TAG_PD_ActionHook_OnComplete;
			Complete.Fragments.Add(NewObject<UPDConsumeInventoryItemFragment>(Use));
			Heal->UseAction = Use;
			if (!Catalog->Initialize({Helmet, Weapon, Ammo, Heal}, Error)) return;
			Inventory->SetCatalogOverride(Catalog);
			AAIController* Controller = World->SpawnActor<AAIController>();
			Controller->Possess(Body);
			ASC = Body->GetPDAbilitySystemComponent();
			Body->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			bReady = ASC && PDCharacterTestUtils::ConfigureHolderSocket(Body);
		}
		~FFixture() { PDTestWorldUtils::DestroyTestWorld(World); }
		int32 Find(FGameplayTag Id) const
		{
			for (const FPDItemContainerEntry& Entry : Inventory->GetEntries()) if (Entry.Item.ItemId == Id) return Entry.SlotIndex;
			return INDEX_NONE;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIInventoryEquipmentTest, "PADO.AI.Inventory.EquipmentLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDAIInventoryEquipmentTest::RunTest(const FString& Parameters)
{
	using namespace PDAIInventoryTests;
	FFixture F;
	if (!TestTrue(*F.Error, F.bReady)) return false;
	TestTrue(TEXT("AI owns the common inventory without PlayerState"), !F.Body->GetPlayerState() && UPDInventoryComponent::FindForPawn(F.Body) == F.Inventory);
	const float Speed = F.Body->GetCharacterMovement()->MaxWalkSpeed;
	F.Inventory->ServerCreateItem(HelmetId, 1);
	TestEqual(TEXT("Common equip command"), F.Inventory->ServerRequestItemAction(EPDInventoryCommandType::Equip, F.Find(HelmetId), 2).Status, EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Armor effect"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetHeadArmorGradeAttribute()), 2.0f);
	TestEqual(TEXT("Direct GE reaches AI movement"), F.Body->GetCharacterMovement()->MaxWalkSpeed, Speed * 1.02f, 0.01f);
	FGameplayAbilitySpecHandle Passive;
	for (const FGameplayAbilitySpec& Spec : F.ASC->GetActivatableAbilities())
	{
		if (Spec.Ability->GetClass() != UPDEquipmentTestPassive::StaticClass()) continue;
		Passive = Spec.Handle;
		FPDItemInstance Source;
		TestTrue(TEXT("Passive source resolves exact equipped instance"), F.Inventory->GetEquipmentItemForAbility(Spec.GetPrimaryInstance(), Source));
		TestTrue(TEXT("Passive runs on AI"), Spec.IsActive());
	}
	TestTrue(TEXT("Passive granted"), Passive.IsValid());
	const int32 Effects = F.ASC->GetActiveEffects(FGameplayEffectQuery()).Num();
	F.Body->InitializeAbilitySystem(F.ASC, F.Body);
	TestEqual(TEXT("Repeated init does not stack equipment effects"), F.ASC->GetActiveEffects(FGameplayEffectQuery()).Num(), Effects);
	F.Inventory->ServerRequestItemAction(EPDInventoryCommandType::Unequip, 2);
	TestNull(TEXT("Passive revoked"), F.ASC->FindAbilitySpecFromHandle(Passive));
	TestEqual(TEXT("Speed restored"), F.Body->GetCharacterMovement()->MaxWalkSpeed, Speed, 0.01f);
	TestEqual(TEXT("Armor removed"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetHeadArmorGradeAttribute()), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIInventoryUseTest, "PADO.AI.Inventory.UseReloadAndDeath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDAIInventoryUseTest::RunTest(const FString& Parameters)
{
	using namespace PDAIInventoryTests;
	FFixture F;
	if (!TestTrue(*F.Error, F.bReady)) return false;
	F.Inventory->ServerCreateItem(AmmoId, 4);
	APDWorldItemActor* Gun = PDItemTestUtils::SpawnHeldItem(*F.World, *F.Weapon);
	if (!TestTrue(TEXT("Direct BP pickup enters AI equipment"), F.Body->GetHeldItemComponent()->TryPickUp(Gun))) return false;
	TestEqual(TEXT("Weapon registered once"), F.Inventory->GetEquipment().GetEntries().Num(), 1);
	TestTrue(TEXT("Weapon links inventory"), Gun->IsEquippedBy(F.Inventory));
	UPDWeaponMagazineComponent* Magazine = Gun->GetMagazineComponent();
	while (Magazine->GetCurrentMagazineAmmo() > 0) Magazine->TryConsumeRound();
	TestTrue(TEXT("Common reload"), F.Body->GetHeldItemComponent()->TryReloadHeldItem());
	TestEqual(TEXT("Reload uses carried ammo"), F.Inventory->CountByItemId(AmmoId), 1);
	TestEqual(TEXT("Reload fills magazine"), Magazine->GetCurrentMagazineAmmo(), 3);
	F.Body->SetCombatAiming(true);
	TestTrue(TEXT("AI fires shared weapon action"), F.Body->GetHeldItemComponent()->PressHeldItemUse());
	F.Body->GetHeldItemComponent()->ReleaseHeldItemUse();
	F.Body->SetCombatAiming(false);
	TestEqual(TEXT("Actual shot consumes one round"), Magazine->GetCurrentMagazineAmmo(), 2);
	while (Magazine->GetCurrentMagazineAmmo() > 0) Magazine->TryConsumeRound();
	F.Body->GetHeldItemComponent()->TryReloadHeldItem();
	TestEqual(TEXT("Partial reload uses final reserve round"), Magazine->GetCurrentMagazineAmmo(), 1);
	Magazine->TryConsumeRound();
	TestFalse(TEXT("No infinite ammunition"), F.Body->GetHeldItemComponent()->TryReloadHeldItem());
	F.Inventory->ServerCreateItem(HealId, 2);
	F.ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 40.0f);
	TestEqual(TEXT("Use straight from bag"), F.Inventory->ServerRequestItemAction(EPDInventoryCommandType::UseItem, F.Find(HealId)).Status, EPDInventoryCommandStatus::Applied);
	PDTestWorldUtils::AdvanceTimers(*F.World, 0.2f);
	TestEqual(TEXT("Bag heal applies"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 60.0f);
	TestEqual(TEXT("Only completed use consumes item"), F.Inventory->CountByItemId(HealId), 1);
	F.Inventory->ServerRequestItemAction(EPDInventoryCommandType::RegisterQuickslot, F.Find(HealId), 0);
	TestTrue(TEXT("Draw consumable"), F.Inventory->ServerSelectQuickslot(0));
	TestTrue(TEXT("Use held consumable"), F.Body->GetHeldItemComponent()->PressHeldItemUse());
	F.Body->GetHeldItemComponent()->ReleaseHeldItemUse();
	PDTestWorldUtils::AdvanceTimers(*F.World, 0.2f);
	TestEqual(TEXT("Held heal applies"), F.ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 80.0f);
	TestEqual(TEXT("Last item consumed"), F.Inventory->CountByItemId(HealId), 0);
	TestNull(TEXT("Empty quickslot destroys presentation actor"), F.Body->GetHeldItemComponent()->GetHeldItem());
	F.Inventory->ServerSelectEquipmentSlot(0);
	F.Inventory->ServerCreateItem(HelmetId, 1);
	F.Inventory->ServerRequestItemAction(EPDInventoryCommandType::Equip, F.Find(HelmetId), 2);
	F.Body->ReleaseBelongingsOnDeath();
	TestEqual(TEXT("Equipment moved to corpse"), F.Inventory->GetEquipment().GetEntries().Num(), 0);
	TestEqual(TEXT("Weapon and helmet loot use real inventory"), F.Body->GetCorpseLootComponent()->GetContainer().GetEntries().Num(), 2);
	TestNull(TEXT("Hand actor cleared without duplicating weapon"), F.Body->GetHeldItemComponent()->GetHeldItem());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIInventoryPresetTest, "PADO.AI.Inventory.PresetIsInitialSupply",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDAIInventoryPresetTest::RunTest(const FString& Parameters)
{
	using namespace PDAIInventoryTests;
	FFixture F;
	if (!TestTrue(*F.Error, F.bReady)) return false;
	UPDItemDefinition* Secondary = MakeDefinition(SecondaryWeaponId);
	UPDItemMagazineTrait* SecondaryMagazine = NewObject<UPDItemMagazineTrait>(Secondary);
	SecondaryMagazine->Capacity = 7;
	SecondaryMagazine->Caliber = Caliber;
	SecondaryMagazine->StartingAmmoItemId = AmmoId;
	Secondary->Traits.Add(SecondaryMagazine);
	Secondary->UseAction = F.Weapon->UseAction;
	F.Catalog = NewObject<UPDItemCatalog>();
	if (!TestTrue(*F.Error, F.Catalog->Initialize({F.Helmet, F.Weapon, F.Ammo, F.Heal, Secondary}, F.Error))) return false;
	F.Inventory->SetCatalogOverride(F.Catalog);
	UPDAIEquipmentPreset* Preset = NewObject<UPDAIEquipmentPreset>();
	Preset->Helmet = F.Helmet;
	Preset->PrimaryWeapon = F.Weapon;
	Preset->SecondaryWeapon = Secondary;
	FPDAIStartingItem& Supply = Preset->StartingItems.AddDefaulted_GetRef();
	Supply.Definition = F.Ammo;
	Supply.Quantity = 5;
	F.Body->GetAIEquipmentComponent()->SetEquipmentPreset(Preset);
	TestEqual(TEXT("Preset uses inventory equipment"), F.Inventory->GetEquipment().GetEntries().Num(), 3);
	TestEqual(TEXT("Initial supply given"), F.Inventory->CountByItemId(AmmoId), 5);
	const FPDItemInstance* SecondaryItem = F.Inventory->GetEquipment().FindBySlot(1);
	if (!TestNotNull(TEXT("Secondary weapon granted"), SecondaryItem)) return false;
	TestEqual(TEXT("Secondary uses its own magazine capacity"), SecondaryItem->LoadedAmmo, 7);
	TestEqual(TEXT("Secondary uses its starting ammunition"), SecondaryItem->LoadedAmmoItemId, AmmoId.GetTag());
	APDWorldItemActor* Gun = F.Body->GetHeldItemComponent()->GetHeldItem();
	if (!TestNotNull(TEXT("Primary weapon held"), Gun)) return false;
	UPDWeaponMagazineComponent* Magazine = Gun->GetMagazineComponent();
	TestEqual(TEXT("New primary starts fully loaded"), Magazine->GetCurrentMagazineAmmo(), 3);
	TestTrue(TEXT("Primary can fire without an initial reload"), Magazine->TryConsumeRound());
	F.Inventory->ServerConsumeByItemId(AmmoId, 2);
	const FGuid WeaponInstance = F.Inventory->GetEquipment().FindBySlot(0)->InstanceId;
	F.Body->GetAIEquipmentComponent()->RefreshEquipment();
	TestEqual(TEXT("Refresh does not replenish supplies"), F.Inventory->CountByItemId(AmmoId), 3);
	TestEqual(TEXT("Refresh preserves exact weapon"), F.Inventory->GetEquipment().FindBySlot(0)->InstanceId, WeaponInstance);
	TestEqual(TEXT("Refresh does not refill the magazine"), Magazine->GetCurrentMagazineAmmo(), 2);
	F.Body->GetAIEquipmentComponent()->SetEquipmentPreset(nullptr);
	TestEqual(TEXT("Unequipped items retained in storage"), F.Inventory->CountByItemId(HelmetId), 1);
	TestEqual(TEXT("Unequipped weapon retained in storage"), F.Inventory->CountByItemId(WeaponId), 1);
	TestEqual(TEXT("Effect removed by common inventory"), F.ASC->GetNumericAttribute(UPDCombatAttributeSet::GetHeadArmorGradeAttribute()), 0.0f);
	F.Body->GetAIEquipmentComponent()->SetEquipmentPreset(Preset);
	TestEqual(TEXT("Preset swap does not replenish supplies"), F.Inventory->CountByItemId(AmmoId), 3);
	TestEqual(TEXT("Re-equipping reuses the owned weapon"), F.Inventory->GetEquipment().FindBySlot(0)->InstanceId, WeaponInstance);
	TestEqual(TEXT("Re-equipping preserves remaining rounds"), F.Inventory->GetEquipment().FindBySlot(0)->LoadedAmmo, 2);
	TestEqual(TEXT("Re-equipping preserves ammunition kind"), F.Inventory->GetEquipment().FindBySlot(0)->LoadedAmmoItemId, AmmoId.GetTag());
	TestEqual(TEXT("Re-equipping does not clone the stored weapon"), F.Inventory->CountByItemId(WeaponId), 0);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIInventoryAmmoSupplyTest, "PADO.AI.Inventory.AmmoSupplyConsumesThenRefills",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDAIInventoryAmmoSupplyTest::RunTest(const FString& Parameters)
{
	using namespace PDAIInventoryTests;
	FFixture F;
	if (!TestTrue(*F.Error, F.bReady)) return false;
	UPDAIEquipmentPreset* Preset = NewObject<UPDAIEquipmentPreset>();
	Preset->PrimaryWeapon = F.Weapon;
	FPDAIStartingItem& Ammo = Preset->StartingItems.AddDefaulted_GetRef();
	Ammo.Definition = F.Ammo;
	Ammo.Quantity = 5;
	FPDAIStartingItem& Heal = Preset->StartingItems.AddDefaulted_GetRef();
	Heal.Definition = F.Heal;
	Heal.Quantity = 2;
	Preset->AmmoSupplyPolicy = NewObject<UPDAIAmmoSupplyPolicy>(Preset);
	F.Body->GetAIEquipmentComponent()->SetEquipmentPreset(Preset);
	UPDHeldItemComponent* Hand = F.Body->GetHeldItemComponent();
	APDWorldItemActor* Gun = Hand->GetHeldItem();
	if (!TestNotNull(TEXT("Preset weapon"), Gun)) return false;
	UPDWeaponMagazineComponent* Magazine = Gun->GetMagazineComponent();
	TestEqual(TEXT("Supply policy also starts with a loaded weapon"), Magazine->GetCurrentMagazineAmmo(), 3);
	TestEqual(TEXT("Initial magazine does not consume reserve"), F.Inventory->CountByItemId(AmmoId), 5);
	while (Magazine->GetCurrentMagazineAmmo() > 0) Magazine->TryConsumeRound();
	TestTrue(TEXT("Reload consumes carried ammunition"), Hand->TryReloadHeldItem());
	TestEqual(TEXT("Common magazine gets three real rounds"), Magazine->GetCurrentMagazineAmmo(), 3);
	TestEqual(TEXT("Supply restores only reserve to target"), F.Inventory->CountByItemId(AmmoId), 5);
	F.Inventory->ServerConsumeByItemId(AmmoId, 5);
	TestEqual(TEXT("Exhausted reserve is replenished once"), F.Inventory->CountByItemId(AmmoId), 5);
	F.Body->GetAIEquipmentComponent()->RefreshEquipment();
	TestEqual(TEXT("Refresh cannot accumulate ammunition"), F.Inventory->CountByItemId(AmmoId), 5);
	F.Inventory->ServerConsumeByItemId(HealId, 1);
	TestEqual(TEXT("Consumables are never auto-supplied"), F.Inventory->CountByItemId(HealId), 1);
	UPDAIEquipmentPreset* Finite = NewObject<UPDAIEquipmentPreset>();
	Finite->PrimaryWeapon = F.Weapon;
	Finite->StartingItems = Preset->StartingItems;
	F.Body->GetAIEquipmentComponent()->SetEquipmentPreset(Finite);
	while (Magazine->GetCurrentMagazineAmmo() > 0) Magazine->TryConsumeRound();
	TestTrue(TEXT("Same reload path after disabling supply"), Hand->TryReloadHeldItem());
	TestEqual(TEXT("Without policy the inventory really loses rounds"), F.Inventory->CountByItemId(AmmoId), 2);
	F.Body->GetAIEquipmentComponent()->SetEquipmentPreset(Preset);
	TestEqual(TEXT("Re-enabling fills only the missing three rounds"), F.Inventory->CountByItemId(AmmoId), 5);
	TestEqual(TEXT("Changing supply policy preserves the hand actor"), Hand->GetHeldItem(), Gun);
	F.Body->ReleaseBelongingsOnDeath();
	TestEqual(TEXT("Corpse receives remaining reserve only"), F.Body->GetCorpseLootComponent()->GetContainer().CountByItemId(AmmoId), 5);
	TestEqual(TEXT("Moving inventory to corpse cannot trigger resupply"), F.Inventory->CountByItemId(AmmoId), 0);
	F.Inventory->ServerCreateItem(HealId, 1);
	TestEqual(TEXT("Later inventory events cannot supply a corpse"), F.Inventory->CountByItemId(AmmoId), 0);
	return true;
}

namespace PDAIInventoryTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AdvancedAmmoId, "Item.Id.Ammo.Test.AIInventory.Advanced");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(OtherCaliber, "Item.Caliber.Test.AIInventory.Other");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIInventoryStartingLoadedAmmoTest, "PADO.AI.Inventory.StartingLoadedAmmo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDAIInventoryStartingLoadedAmmoTest::RunTest(const FString& Parameters)
{
	using namespace PDAIInventoryTests;
	FFixture F;
	if (!TestTrue(*F.Error, F.bReady)) return false;
	// 강한 적은 고급탄으로 시작한다. 예비탄도 같은 탄이라 첫 탄창 뒤에도 같은 탄으로 재장전한다.
	UPDItemDefinition* Advanced = MakeDefinition(AdvancedAmmoId);
	Advanced->MaxStackSize = 100;
	UPDItemAmmoTrait* AdvancedTrait = NewObject<UPDItemAmmoTrait>(Advanced);
	AdvancedTrait->Caliber = Caliber;
	Advanced->Traits.Add(AdvancedTrait);
	F.Catalog = NewObject<UPDItemCatalog>();
	if (!TestTrue(*F.Error, F.Catalog->Initialize({F.Helmet, F.Weapon, F.Ammo, F.Heal, Advanced}, F.Error))) return false;
	F.Inventory->SetCatalogOverride(F.Catalog);
	UPDAIEquipmentPreset* Preset = NewObject<UPDAIEquipmentPreset>();
	Preset->PrimaryWeapon = F.Weapon;
	Preset->StartingLoadedAmmo = Advanced;
	FPDAIStartingItem& Reserve = Preset->StartingItems.AddDefaulted_GetRef();
	Reserve.Definition = Advanced;
	Reserve.Quantity = 5;
	Preset->AmmoSupplyPolicy = NewObject<UPDAIAmmoSupplyPolicy>(Preset);
	F.Body->GetAIEquipmentComponent()->SetEquipmentPreset(Preset);
	const FPDItemInstance* Primary = F.Inventory->GetEquipment().FindBySlot(0);
	if (!TestNotNull(TEXT("Primary weapon granted"), Primary)) return false;
	TestEqual(TEXT("New weapon starts with the preset ammunition"), Primary->LoadedAmmoItemId, AdvancedAmmoId.GetTag());
	TestEqual(TEXT("Magazine still starts full"), Primary->LoadedAmmo, 3);
	UPDHeldItemComponent* Hand = F.Body->GetHeldItemComponent();
	APDWorldItemActor* Gun = Hand->GetHeldItem();
	if (!TestNotNull(TEXT("Preset weapon held"), Gun)) return false;
	UPDWeaponMagazineComponent* Magazine = Gun->GetMagazineComponent();
	while (Magazine->GetCurrentMagazineAmmo() > 0) Magazine->TryConsumeRound();
	TestTrue(TEXT("Empty magazine reloads from the matching reserve"), Hand->TryReloadHeldItem());
	TestEqual(TEXT("Reload refills with the same ammunition"), Magazine->GetCurrentMagazineAmmo(), 3);
	TestEqual(TEXT("Reserve is kept at its target"), F.Inventory->CountByItemId(AdvancedAmmoId), 5);
	TestEqual(TEXT("No basic ammunition is involved"), F.Inventory->CountByItemId(AmmoId), 0);

	// 무기에 맞지 않는 탄을 넣으면 무기의 시작 탄종으로 장전한다.
	const UPDItemMagazineTrait* WeaponMagazine = F.Weapon->FindTrait<UPDItemMagazineTrait>();
	if (!TestNotNull(TEXT("Weapon magazine trait"), WeaponMagazine)) return false;
	AdvancedTrait->Caliber = OtherCaliber;
	TestEqual(TEXT("Mismatched ammunition falls back to the weapon's starting ammunition"),
		Preset->ResolveStartingLoadedAmmo(*WeaponMagazine, *F.Catalog), AmmoId.GetTag());
	Preset->StartingLoadedAmmo = nullptr;
	AdvancedTrait->Caliber = Caliber;
	TestEqual(TEXT("Empty field keeps the weapon's starting ammunition"),
		Preset->ResolveStartingLoadedAmmo(*WeaponMagazine, *F.Catalog), AmmoId.GetTag());
	return true;
}
#endif
