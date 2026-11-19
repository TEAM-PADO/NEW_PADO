#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PADO/Core/Raid/PDRaidGameState.h"
#include "PADO/Core/Station/PDStationGameState.h"
#include "PADO/Core/Station/Struct/PDStationParticipant.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/Inventory/PDInventoryPresentation.h"
#include "NativeGameplayTags.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Definition/PDTimedActionDefinition.h"
#include "PADO/AbilitySystem/Rules/PDUserValueRules.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AbilitySystem/Fragment/PDRestoreHealthFragment.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Targeting/PDEventOrSelfTargeting.h"
#include "PADO/AbilitySystem/Definition/PDSingleActionDefinition.h"
#include "PADO/AbilitySystem/Fragment/PDThrowProjectileFragment.h"
#include "PADO/AbilitySystem/Projectile/PDActionProjectile.h"
#include "PADO/AbilitySystem/Targeting/PDSelfTargeting.h"
#include "TPSCharacterMovementComponent.h"
#include "PADO/Character/PDPlayerController.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "GameFramework/PlayerState.h"
#include "PADO/Inventory/Loot/PDCorpseLootComponent.h"
#include "PADO/Inventory/Loot/PDLootBoxActor.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PADO/Inventory/Loot/PDLootTable.h"
#include "PADO/Inventory/Stash/PDStashAccessComponent.h"
#include "PADO/Inventory/PDInventoryCommandComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Fragment/PDConsumeInventoryItemFragment.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Item/Tag/PDItemGameplayTags.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#include "PADO/Item/Trait/PDItemQuickslotTrait.h"
#include "PADO/NPC/PDServiceNPC.h"
#include "PADO/UI/Inventory/PDInventoryItemWidget.h"
#include "PADO/UI/Inventory/PDInventoryUISettings.h"
#include "PADO/UI/NPC/PDServiceNPCUIUtils.h"
#include "PADO/UI/NPC/PDTradeViewModel.h"
#include "PADO/UI/NPC/Widget/PDNPCTradeWidget.h"
#include "PADO/UI/NPC/Widget/PDTradeInventoryPanel.h"
#include "PADO/UI/Inventory/PDStashPageTabsWidget.h"
#include "PADO/UI/PDUISettings.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#include "UObject/UObjectIterator.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace PDInventoryTests
{
	// 시험용 종류다. 실제 아이템 ID(Item.Id.*)와 섞이지 않게 별도 뿌리를 쓴다.
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Ammo, "Test.Item.Ammo");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Material, "Test.Item.Material");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Rare, "Test.Item.Rare");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Weapon, "Test.Item.Weapon");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Unknown, "Test.Item.Unknown");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Heal, "Test.Item.Heal");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Bandage, "Test.Item.Bandage");

	constexpr int32 WeaponMagazineCapacity = 12;

	/** 기획 시험값과 같은 꼴의 정의다. 탄창 크기가 0보다 크면 탄창 Trait을 넣는다. */
	UPDItemDefinition* MakeDefinition(
		FGameplayTag ItemId,
		int32 MaxStackSize,
		float Weight,
		int32 MagazineCapacity = 0)
	{
		UPDItemDefinition* Definition = NewObject<UPDItemDefinition>(GetTransientPackage());
		Definition->ItemId = ItemId;
		Definition->MaxStackSize = MaxStackSize;
		Definition->Weight = Weight;
		Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
		Definition->Presentation.bSimulatePhysicsInWorld = false;
		if (MagazineCapacity > 0)
		{
			UPDItemMagazineTrait* Magazine = NewObject<UPDItemMagazineTrait>(Definition);
			Magazine->Capacity = MagazineCapacity;
			Definition->Traits.Add(Magazine);
		}
		return Definition;
	}

	/** 탄(60개 스택, 0.01kg), 일반 재료(20개, 0.5kg), 희귀 재료(쌓지 않음, 3kg), 무기(1kg, 12발). */
	UPDItemCatalog* MakeCatalog()
	{
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>(GetTransientPackage());
		FString Error;
		Catalog->Initialize(
			{
				MakeDefinition(TAG_Test_Ammo, 60, 0.01f),
				MakeDefinition(TAG_Test_Material, 20, 0.5f),
				MakeDefinition(TAG_Test_Rare, 1, 3.0f),
				MakeDefinition(TAG_Test_Weapon, 1, 1.0f, WeaponMagazineCapacity)
			},
			Error);
		return Catalog;
	}

	bool IsSuccess(EPDItemContainerResult Result)
	{
		return Result == EPDItemContainerResult::Success;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryDefinitionStackRulesTest,
	"PADO.Inventory.Definition.StackRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryDefinitionStackRulesTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FString Error;

	const UPDItemDefinition* Material = MakeDefinition(TAG_Test_Material, 20, 0.5f);
	TestTrue(TEXT("쌓이는 재료 정의는 유효하다."), Material->Validate(Error));
	TestTrue(TEXT("최대 스택이 1보다 크면 쌓인다."), Material->SupportsStacking());

	TestFalse(TEXT("최대 스택 0은 거부한다."), MakeDefinition(TAG_Test_Material, 0, 0.5f)->Validate(Error));
	TestFalse(TEXT("음수 무게는 거부한다."), MakeDefinition(TAG_Test_Material, 20, -1.0f)->Validate(Error));

	const UPDItemDefinition* Weapon = MakeDefinition(TAG_Test_Weapon, 1, 1.0f, WeaponMagazineCapacity);
	TestTrue(TEXT("탄창 무기 정의는 유효하다."), Weapon->Validate(Error));
	TestTrue(TEXT("탄창 무기는 개체마다 상태가 다르다."), Weapon->RequiresSingleInstance());
	TestFalse(TEXT("탄창 무기는 쌓지 않는다."), Weapon->SupportsStacking());
	TestFalse(TEXT("탄창 무기의 최대 스택이 1이 아니면 거부한다."),
		MakeDefinition(TAG_Test_Weapon, 5, 1.0f, WeaponMagazineCapacity)->Validate(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryCatalogTest,
	"PADO.Inventory.Catalog.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryCatalogTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FString Error;

	UPDItemCatalog* Duplicate = NewObject<UPDItemCatalog>(GetTransientPackage());
	TestFalse(TEXT("ItemId가 겹치면 초기화하지 않는다."),
		Duplicate->Initialize(
			{ MakeDefinition(TAG_Test_Material, 20, 0.5f), MakeDefinition(TAG_Test_Material, 10, 1.0f) },
			Error));
	TestFalse(TEXT("거부된 카탈로그는 초기화되지 않은 상태다."), Duplicate->IsInitialized());

	UPDItemCatalog* MissingId = NewObject<UPDItemCatalog>(GetTransientPackage());
	TestFalse(TEXT("ItemId가 없는 정의는 거부한다."),
		MissingId->Initialize({ MakeDefinition(FGameplayTag(), 20, 0.5f) }, Error));

	UPDItemCatalog* Catalog = MakeCatalog();
	TestTrue(TEXT("카탈로그를 초기화한다."), Catalog->IsInitialized());
	TestNotNull(TEXT("종류로 정의를 찾는다."), Catalog->FindDefinition(TAG_Test_Ammo));
	TestNull(TEXT("없는 종류는 찾지 못한다."), Catalog->FindDefinition(TAG_Test_Unknown));
	TestFalse(TEXT("한 번 초기화한 카탈로그는 다시 초기화하지 않는다."), Catalog->Initialize({}, Error));

	FPDItemInstance Material = FPDItemInstance::MakeNew(TAG_Test_Material, 5);
	TestTrue(TEXT("한도 안의 재료는 유효하다."), Catalog->ValidateInstance(Material, Error));
	Material.Quantity = 21;
	TestFalse(TEXT("스택 한도를 넘는 수량은 거부한다."), Catalog->ValidateInstance(Material, Error));
	Material.Quantity = 0;
	TestFalse(TEXT("수량 0은 거부한다."), Catalog->ValidateInstance(Material, Error));
	Material.Quantity = 5;
	Material.LoadedAmmo = 3;
	TestFalse(TEXT("탄창이 없는 아이템의 장전 탄은 거부한다."), Catalog->ValidateInstance(Material, Error));

	FPDItemInstance NoId = FPDItemInstance::MakeNew(TAG_Test_Material, 5);
	NoId.InstanceId.Invalidate();
	TestFalse(TEXT("ID가 없는 인스턴스는 거부한다."), Catalog->ValidateInstance(NoId, Error));
	TestFalse(TEXT("알 수 없는 종류는 거부한다."),
		Catalog->ValidateInstance(FPDItemInstance::MakeNew(TAG_Test_Unknown, 1), Error));

	FPDItemInstance Weapon = FPDItemInstance::MakeNew(TAG_Test_Weapon, 1);
	Weapon.LoadedAmmo = WeaponMagazineCapacity;
	TestTrue(TEXT("탄창 크기만큼 장전된 무기는 유효하다."), Catalog->ValidateInstance(Weapon, Error));
	Weapon.LoadedAmmo = WeaponMagazineCapacity + 1;
	TestFalse(TEXT("탄창 크기를 넘는 장전 탄은 거부한다."), Catalog->ValidateInstance(Weapon, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryAddAllTest,
	"PADO.Inventory.Container.AddAll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryAddAllTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	const UPDItemCatalog& Catalog = *MakeCatalog();

	// 기획 시험값의 레이드 인벤토리다. 8슬롯, 20kg.
	FPDItemContainer Inventory(8, 20.0f);
	const FPDItemInstance First = FPDItemInstance::MakeNew(TAG_Test_Ammo, 40);
	TestTrue(TEXT("탄 40발을 담는다."), IsSuccess(Inventory.TryAddAll(First, Catalog)));
	const FPDItemInstance Second = FPDItemInstance::MakeNew(TAG_Test_Ammo, 50);
	TestTrue(TEXT("탄 50발을 더 담는다."), IsSuccess(Inventory.TryAddAll(Second, Catalog)));
	TestEqual(TEXT("같은 종류 스택부터 채운다."), Inventory.FindBySlot(0)->Quantity, 60);
	TestTrue(TEXT("채운 스택은 원래 ID를 유지한다."), Inventory.FindBySlot(0)->InstanceId == First.InstanceId);
	TestEqual(TEXT("남은 수량은 빈 슬롯에 둔다."), Inventory.FindBySlot(1)->Quantity, 30);
	TestTrue(TEXT("빈 슬롯에 놓인 스택은 들어온 ID를 유지한다."),
		Inventory.FindBySlot(1)->InstanceId == Second.InstanceId);

	const FPDItemInstance Large = FPDItemInstance::MakeNew(TAG_Test_Ammo, 100);
	TestTrue(TEXT("한 스택 한도보다 큰 묶음도 담는다."), IsSuccess(Inventory.TryAddAll(Large, Catalog)));
	TestEqual(TEXT("기존 스택을 먼저 채운다."), Inventory.FindBySlot(1)->Quantity, 60);
	TestTrue(TEXT("첫 새 스택은 들어온 ID다."), Inventory.FindBySlot(2)->InstanceId == Large.InstanceId);
	TestEqual(TEXT("첫 새 스택은 한도까지 찬다."), Inventory.FindBySlot(2)->Quantity, 60);
	TestEqual(TEXT("넘친 수량은 다음 빈 슬롯에 둔다."), Inventory.FindBySlot(3)->Quantity, 10);
	TestTrue(TEXT("넘친 스택은 새 ID를 받는다."),
		Inventory.FindBySlot(3)->InstanceId.IsValid() &&
			Inventory.FindBySlot(3)->InstanceId != Large.InstanceId);
	TestEqual(TEXT("탄 합계는 190발이다."), Inventory.CountByItemId(TAG_Test_Ammo), 190);
	TestEqual(TEXT("탄 무게는 한 발 0.01kg이다."), Inventory.GetTotalWeight(Catalog), 1.9f, 0.001f);

	FPDItemInstance Weapon = FPDItemInstance::MakeNew(TAG_Test_Weapon, 1);
	Weapon.LoadedAmmo = 7;
	TestTrue(TEXT("장전된 무기를 담는다."), IsSuccess(Inventory.TryAddAll(Weapon, Catalog)));
	TestEqual(TEXT("무기는 장전 탄 수를 그대로 가진다."), Inventory.FindBySlot(4)->LoadedAmmo, 7);
	TestEqual(TEXT("무기 무게는 장전 탄과 상관없는 고정값이다."), Inventory.GetTotalWeight(Catalog), 2.9f, 0.001f);

	TestTrue(TEXT("같은 ID가 이미 있으면 거부한다."),
		Inventory.TryAddAll(Weapon, Catalog) == EPDItemContainerResult::InvalidRequest);
	TestTrue(TEXT("알 수 없는 종류는 거부한다."),
		Inventory.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Unknown, 1), Catalog) ==
			EPDItemContainerResult::UnknownItem);
	TestTrue(TEXT("쌓지 않는 아이템은 한 개씩만 담는다."),
		Inventory.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Rare, 2), Catalog) ==
			EPDItemContainerResult::InvalidRequest);

	// 묶음 전체가 슬롯에 들어가지 않으면 일부만 담지 않는다.
	FPDItemContainer TwoSlots(2, FPDItemContainer::UnlimitedWeight);
	TwoSlots.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Material, 20), Catalog);
	const TArray<FPDItemContainerEntry> BeforeSlots = TwoSlots.GetEntries();
	TestTrue(TEXT("슬롯이 모자라면 전체를 거부한다."),
		TwoSlots.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Material, 25), Catalog) ==
			EPDItemContainerResult::NotEnoughSlots);
	TestTrue(TEXT("거부되면 내용이 그대로다."),
		TwoSlots.GetEntries().Num() == BeforeSlots.Num() &&
			TwoSlots.FindBySlot(0)->Quantity == 20);

	// 묶음 전체가 무게 한도를 넘으면 일부만 담지 않는다.
	FPDItemContainer Heavy(8, 20.0f);
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Heavy.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Rare, 1), Catalog);
	}
	TestEqual(TEXT("희귀 재료 6개는 18kg이다."), Heavy.GetTotalWeight(Catalog), 18.0f, 0.001f);
	TestTrue(TEXT("20kg을 넘으면 거부한다."),
		Heavy.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Rare, 1), Catalog) ==
			EPDItemContainerResult::OverWeight);
	TestEqual(TEXT("무게로 거부되면 내용이 그대로다."), Heavy.GetUsedSlotCount(), 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryMoveSwapMergeTest,
	"PADO.Inventory.Container.MoveSwapMerge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryMoveSwapMergeTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	const UPDItemCatalog& Catalog = *MakeCatalog();

	// 슬롯 0에 재료, 슬롯 1에 희귀 재료를 둔다.
	FPDItemContainer Inventory(8, FPDItemContainer::UnlimitedWeight);
	const FPDItemInstance Material = FPDItemInstance::MakeNew(TAG_Test_Material, 15);
	Inventory.TryAddAll(Material, Catalog);
	const FPDItemInstance Rare = FPDItemInstance::MakeNew(TAG_Test_Rare, 1);
	Inventory.TryAddAll(Rare, Catalog);

	// 이동
	TestTrue(TEXT("빈 슬롯으로 옮긴다."), IsSuccess(Inventory.TryMove(0, 5)));
	TestTrue(TEXT("옮겨도 ID가 그대로다."), Inventory.FindBySlot(5)->InstanceId == Material.InstanceId);
	TestNull(TEXT("원래 슬롯은 빈다."), Inventory.FindBySlot(0));
	TestTrue(TEXT("차 있는 슬롯으로는 옮기지 않는다."),
		Inventory.TryMove(5, 1) == EPDItemContainerResult::InvalidRequest);
	TestTrue(TEXT("용량 밖 슬롯으로는 옮기지 않는다."),
		Inventory.TryMove(5, 8) == EPDItemContainerResult::InvalidRequest);

	// 바꾸기
	TestTrue(TEXT("두 스택의 자리를 바꾼다."), IsSuccess(Inventory.TrySwap(1, 5)));
	TestTrue(TEXT("바꾼 뒤 슬롯 1은 재료다."), Inventory.FindBySlot(1)->InstanceId == Material.InstanceId);
	TestTrue(TEXT("바꾼 뒤 슬롯 5는 희귀 재료다."), Inventory.FindBySlot(5)->InstanceId == Rare.InstanceId);
	TestTrue(TEXT("빈 슬롯과는 바꾸지 않는다."),
		Inventory.TrySwap(1, 0) == EPDItemContainerResult::InvalidRequest);

	// 합치기: 슬롯 0에 15개, 다른 컨테이너에서 가져온 10개를 슬롯 1에 둔다.
	FPDItemContainer Merge(8, FPDItemContainer::UnlimitedWeight);
	FPDItemContainer Spare(8, FPDItemContainer::UnlimitedWeight);
	const FPDItemInstance Target = FPDItemInstance::MakeNew(TAG_Test_Material, 15);
	Merge.TryAddAll(Target, Catalog);
	Spare.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Material, 10), Catalog);
	TestTrue(TEXT("다른 컨테이너의 스택을 지정한 빈 슬롯으로 옮긴다."),
		IsSuccess(FPDItemContainer::TryTransferToSlot(Spare, 0, Merge, 1, Catalog)));

	int32 Moved = 0;
	TestTrue(TEXT("들어가는 만큼 합친다."), IsSuccess(Merge.TryMerge(1, 0, Catalog, Moved)));
	TestEqual(TEXT("5개만 들어간다."), Moved, 5);
	TestEqual(TEXT("받는 스택은 한도까지 찬다."), Merge.FindBySlot(0)->Quantity, 20);
	TestTrue(TEXT("받는 스택의 ID가 남는다."), Merge.FindBySlot(0)->InstanceId == Target.InstanceId);
	TestEqual(TEXT("남은 수량은 원래 슬롯에 남는다."), Merge.FindBySlot(1)->Quantity, 5);
	TestTrue(TEXT("가득 찬 스택에는 합치지 않는다."),
		Merge.TryMerge(1, 0, Catalog, Moved) == EPDItemContainerResult::StackFull);

	// 남은 5개를 나눠 2개짜리 스택을 만든 뒤 다시 합치면, 다 옮겨진 원래 슬롯은 빈다.
	int32 SplitSlot = INDEX_NONE;
	Merge.TrySplit(1, 2, Catalog, SplitSlot);
	TestTrue(TEXT("남은 스택에 합친다."), IsSuccess(Merge.TryMerge(SplitSlot, 1, Catalog, Moved)));
	TestEqual(TEXT("2개가 모두 들어간다."), Moved, 2);
	TestEqual(TEXT("받는 스택은 다시 5개다."), Merge.FindBySlot(1)->Quantity, 5);
	TestNull(TEXT("다 옮겨진 슬롯은 빈다."), Merge.FindBySlot(SplitSlot));

	Merge.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Ammo, 1), Catalog);
	TestTrue(TEXT("다른 종류끼리는 합치지 않는다."),
		Merge.TryMerge(2, 1, Catalog, Moved) == EPDItemContainerResult::InvalidRequest);

	Merge.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Weapon, 1), Catalog);
	Merge.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Weapon, 1), Catalog);
	TestTrue(TEXT("쌓지 않는 아이템끼리는 합치지 않는다."),
		Merge.TryMerge(3, 4, Catalog, Moved) == EPDItemContainerResult::NotStackable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventorySplitRemoveTest,
	"PADO.Inventory.Container.SplitRemove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventorySplitRemoveTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	const UPDItemCatalog& Catalog = *MakeCatalog();

	FPDItemContainer Inventory(3, FPDItemContainer::UnlimitedWeight);
	const FPDItemInstance Nine = FPDItemInstance::MakeNew(TAG_Test_Material, 9);
	Inventory.TryAddAll(Nine, Catalog);

	int32 NewSlot = INDEX_NONE;
	TestTrue(TEXT("전체 수량은 나누지 않는다."),
		Inventory.TrySplit(0, 9, Catalog, NewSlot) == EPDItemContainerResult::InvalidRequest);
	TestTrue(TEXT("0개는 나누지 않는다."),
		Inventory.TrySplit(0, 0, Catalog, NewSlot) == EPDItemContainerResult::InvalidRequest);
	TestTrue(TEXT("4개를 나눈다."), IsSuccess(Inventory.TrySplit(0, 4, Catalog, NewSlot)));
	TestEqual(TEXT("첫 빈 슬롯에 둔다."), NewSlot, 1);
	TestEqual(TEXT("원래 스택에 5개가 남는다."), Inventory.FindBySlot(0)->Quantity, 5);
	TestTrue(TEXT("원래 스택은 ID를 유지한다."), Inventory.FindBySlot(0)->InstanceId == Nine.InstanceId);
	TestTrue(TEXT("나눈 스택은 새 ID를 받는다."),
		Inventory.FindBySlot(1)->InstanceId.IsValid() &&
			Inventory.FindBySlot(1)->InstanceId != Nine.InstanceId);

	FPDItemInstance Weapon = FPDItemInstance::MakeNew(TAG_Test_Weapon, 1);
	Weapon.LoadedAmmo = 9;
	Inventory.TryAddAll(Weapon, Catalog);
	TestTrue(TEXT("쌓지 않는 아이템은 나누지 않는다."),
		Inventory.TrySplit(2, 1, Catalog, NewSlot) == EPDItemContainerResult::NotStackable);
	TestTrue(TEXT("빈 슬롯이 없으면 나누지 않는다."),
		Inventory.TrySplit(0, 2, Catalog, NewSlot) == EPDItemContainerResult::NotEnoughSlots);
	TestEqual(TEXT("나누기에 실패하면 수량이 그대로다."), Inventory.FindBySlot(0)->Quantity, 5);

	FPDItemInstance Removed;
	TestTrue(TEXT("가진 것보다 많이 꺼내지 않는다."),
		Inventory.TryRemove(0, 6, Removed) == EPDItemContainerResult::NotEnoughQuantity);
	TestTrue(TEXT("일부를 꺼낸다."), IsSuccess(Inventory.TryRemove(0, 3, Removed)));
	TestEqual(TEXT("꺼낸 수량이다."), Removed.Quantity, 3);
	TestTrue(TEXT("일부 꺼낸 쪽은 새 ID다."), Removed.InstanceId != Nine.InstanceId);
	TestEqual(TEXT("남은 수량이다."), Inventory.FindBySlot(0)->Quantity, 2);

	TestTrue(TEXT("전부 꺼낸다."), IsSuccess(Inventory.TryRemove(0, 2, Removed)));
	TestTrue(TEXT("전부 꺼내면 ID를 유지한다."), Removed.InstanceId == Nine.InstanceId);
	TestNull(TEXT("전부 꺼낸 슬롯은 빈다."), Inventory.FindBySlot(0));

	TestTrue(TEXT("무기를 꺼낸다."), IsSuccess(Inventory.TryRemove(2, 1, Removed)));
	TestEqual(TEXT("꺼낸 무기는 장전 탄을 그대로 가진다."), Removed.LoadedAmmo, 9);
	TestTrue(TEXT("꺼낸 무기는 ID를 유지한다."), Removed.InstanceId == Weapon.InstanceId);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryTransferTest,
	"PADO.Inventory.Container.Transfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryTransferTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	const UPDItemCatalog& Catalog = *MakeCatalog();

	FPDItemContainer Inventory(8, 20.0f);
	FPDItemContainer Box(4, FPDItemContainer::UnlimitedWeight);
	FPDItemContainer Stash(FPDItemContainer::UnlimitedSlots, FPDItemContainer::UnlimitedWeight);

	Inventory.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Ammo, 30), Catalog);
	const FPDItemInstance Loot = FPDItemInstance::MakeNew(TAG_Test_Ammo, 40);
	Box.TryAddAll(Loot, Catalog);

	TestTrue(TEXT("전리품 스택 전체를 가져온다."),
		IsSuccess(FPDItemContainer::TryTransferAll(Box, 0, Inventory, Catalog)));
	TestEqual(TEXT("같은 종류 스택부터 채운다."), Inventory.FindBySlot(0)->Quantity, 60);
	TestEqual(TEXT("남은 수량은 빈 슬롯에 둔다."), Inventory.FindBySlot(1)->Quantity, 10);
	TestTrue(TEXT("빈 슬롯에 놓인 쪽은 전리품 ID를 유지한다."),
		Inventory.FindBySlot(1)->InstanceId == Loot.InstanceId);
	TestTrue(TEXT("상자는 빈다."), Box.IsEmpty());

	// 무게가 넘치면 양쪽 모두 그대로다.
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Inventory.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Rare, 1), Catalog);
	}
	Box.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Rare, 1), Catalog);
	TestTrue(TEXT("무게를 넘는 전리품은 거부한다."),
		FPDItemContainer::TryTransferAll(Box, 0, Inventory, Catalog) == EPDItemContainerResult::OverWeight);
	TestEqual(TEXT("거부되면 상자에 남는다."), Box.GetUsedSlotCount(), 1);
	TestEqual(TEXT("거부되면 인벤토리가 그대로다."), Inventory.GetUsedSlotCount(), 8);

	// 용량 제한이 없는 창고는 8칸을 넘어 받는다.
	while (!Inventory.IsEmpty())
	{
		const int32 Slot = Inventory.GetEntries()[0].SlotIndex;
		TestTrue(TEXT("창고로 옮긴다."),
			IsSuccess(FPDItemContainer::TryTransferAll(Inventory, Slot, Stash, Catalog)));
	}
	TestTrue(TEXT("창고로 옮긴다."), IsSuccess(FPDItemContainer::TryTransferAll(Box, 0, Stash, Catalog)));
	TestEqual(TEXT("창고는 9칸을 쓴다."), Stash.GetUsedSlotCount(), 9);

	// 지정한 빈 슬롯으로 옮기면 ID와 장전 탄이 그대로다.
	FPDItemInstance Weapon = FPDItemInstance::MakeNew(TAG_Test_Weapon, 1);
	Weapon.LoadedAmmo = 5;
	Box.TryAddAll(Weapon, Catalog);
	TestTrue(TEXT("무기를 인벤토리 3번 슬롯으로 옮긴다."),
		IsSuccess(FPDItemContainer::TryTransferToSlot(Box, 0, Inventory, 3, Catalog)));
	TestTrue(TEXT("옮긴 무기는 ID를 유지한다."), Inventory.FindBySlot(3)->InstanceId == Weapon.InstanceId);
	TestEqual(TEXT("옮긴 무기는 장전 탄을 유지한다."), Inventory.FindBySlot(3)->LoadedAmmo, 5);

	Box.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Rare, 1), Catalog);
	TestTrue(TEXT("차 있는 슬롯으로는 옮기지 않는다."),
		FPDItemContainer::TryTransferToSlot(Box, 0, Inventory, 3, Catalog) ==
			EPDItemContainerResult::InvalidRequest);
	TestTrue(TEXT("같은 컨테이너 안에서는 옮기기 연산을 쓰지 않는다."),
		FPDItemContainer::TryTransferAll(Inventory, 3, Inventory, Catalog) ==
			EPDItemContainerResult::InvalidRequest);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryConsumeTest,
	"PADO.Inventory.Container.ConsumeAndCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryConsumeTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	const UPDItemCatalog& Catalog = *MakeCatalog();

	FPDItemContainer Inventory(8, FPDItemContainer::UnlimitedWeight);
	Inventory.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Material, 25), Catalog);
	Inventory.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Ammo, 10), Catalog);
	TestEqual(TEXT("여러 스택에 걸친 수량을 합한다."), Inventory.CountByItemId(TAG_Test_Material), 25);

	TestTrue(TEXT("모자라면 쓰지 않는다."),
		Inventory.TryConsumeByItemId(TAG_Test_Material, 26) == EPDItemContainerResult::NotEnoughQuantity);
	TestEqual(TEXT("모자라서 거부되면 수량이 그대로다."), Inventory.CountByItemId(TAG_Test_Material), 25);

	TestTrue(TEXT("여러 스택에 걸쳐 쓴다."), IsSuccess(Inventory.TryConsumeByItemId(TAG_Test_Material, 22)));
	TestEqual(TEXT("남은 수량이다."), Inventory.CountByItemId(TAG_Test_Material), 3);
	TestNull(TEXT("앞 슬롯 스택을 먼저 써서 비운다."), Inventory.FindBySlot(0));
	TestEqual(TEXT("다른 종류는 그대로다."), Inventory.CountByItemId(TAG_Test_Ammo), 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryRestoreTest,
	"PADO.Inventory.Container.Restore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryRestoreTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	const UPDItemCatalog& Catalog = *MakeCatalog();
	FString Error;

	auto MakeEntry = [](int32 SlotIndex, const FPDItemInstance& Item)
	{
		FPDItemContainerEntry Entry;
		Entry.SlotIndex = SlotIndex;
		Entry.Item = Item;
		return Entry;
	};

	FPDItemContainer Inventory(8, 20.0f);
	FPDItemInstance Weapon = FPDItemInstance::MakeNew(TAG_Test_Weapon, 1);
	Weapon.LoadedAmmo = 4;
	TestTrue(TEXT("순서가 섞인 저장값도 정렬해 불러온다."),
		Inventory.TryRestore(
			{ MakeEntry(5, Weapon), MakeEntry(2, FPDItemInstance::MakeNew(TAG_Test_Ammo, 60)) },
			Catalog,
			Error));
	TestEqual(TEXT("앞 슬롯이 먼저다."), Inventory.GetEntries()[0].SlotIndex, 2);
	TestEqual(TEXT("불러온 무기는 장전 탄을 유지한다."), Inventory.FindBySlot(5)->LoadedAmmo, 4);

	const FPDItemInstance Ammo = FPDItemInstance::MakeNew(TAG_Test_Ammo, 10);
	TestFalse(TEXT("같은 슬롯이 두 번 나오면 거부한다."),
		Inventory.TryRestore({ MakeEntry(1, Ammo), MakeEntry(1, FPDItemInstance::MakeNew(TAG_Test_Ammo, 5)) },
			Catalog, Error));
	TestFalse(TEXT("같은 ID가 두 번 나오면 거부한다."),
		Inventory.TryRestore({ MakeEntry(1, Ammo), MakeEntry(2, Ammo) }, Catalog, Error));
	TestFalse(TEXT("용량 밖 슬롯은 거부한다."),
		Inventory.TryRestore({ MakeEntry(8, Ammo) }, Catalog, Error));
	FPDItemInstance Overloaded = Weapon;
	Overloaded.LoadedAmmo = WeaponMagazineCapacity + 1;
	TestFalse(TEXT("정의와 맞지 않는 인스턴스는 거부한다."),
		Inventory.TryRestore({ MakeEntry(0, Overloaded) }, Catalog, Error));
	TestEqual(TEXT("거부되면 내용이 그대로다."), Inventory.GetUsedSlotCount(), 2);
	return true;
}

namespace PDInventoryTests
{
	/** 화면에서 본 지금 상태로 요청을 만든다. */
	FPDInventoryCommand MakeCommand(
		const UPDInventoryComponent& Inventory,
		EPDInventoryCommandType Type,
		int32 SourceSlot,
		int32 TargetSlot,
		int32 Quantity = 0)
	{
		FPDInventoryCommand Command;
		Command.Type = Type;
		Command.SourceSlot = SourceSlot;
		Command.TargetSlot = TargetSlot;
		Command.Quantity = Quantity;
		if (const FPDItemInstance* Source = Inventory.GetContainer().FindBySlot(SourceSlot))
		{
			Command.ExpectedSourceId = Source->InstanceId;
			Command.ExpectedSourceQuantity = Source->Quantity;
		}
		if (const FPDItemInstance* Target = Inventory.GetContainer().FindBySlot(TargetSlot))
		{
			Command.ExpectedTargetId = Target->InstanceId;
		}
		return Command;
	}

	/** 시험용 카탈로그를 쓰는 플레이어 인벤토리다. */
	UPDInventoryComponent* SpawnInventory(UWorld* World, APDPlayerState*& OutPlayerState)
	{
		OutPlayerState = PDCharacterTestUtils::SpawnPlayerState(World);
		UPDInventoryComponent* Inventory =
			OutPlayerState ? OutPlayerState->GetInventoryComponent() : nullptr;
		if (Inventory)
		{
			Inventory->SetCatalogOverride(MakeCatalog());
		}
		return Inventory;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryComponentServerApiTest,
	"PADO.Inventory.Component.ServerApi",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryComponentServerApiTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	APDPlayerState* PlayerState = nullptr;
	UPDInventoryComponent* Inventory = SpawnInventory(World, PlayerState);
	if (!TestNotNull(TEXT("PlayerState에 인벤토리가 있다."), Inventory))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	TestEqual(TEXT("기본 슬롯은 8칸이다."), Inventory->GetSlotCapacity(), 8);
	TestEqual(TEXT("기본 무게 한도는 20kg이다."), Inventory->GetMaxWeight(), 20.0f, 0.001f);
	TestEqual(TEXT("처음 Revision은 0이다."), Inventory->GetRevision(), 0);

	TestTrue(TEXT("재료 25개를 만든다."),
		IsSuccess(Inventory->ServerCreateItem(TAG_Test_Material, 25)));
	TestEqual(TEXT("바뀌면 Revision이 오른다."), Inventory->GetRevision(), 1);
	TestEqual(TEXT("재료 25개다."), Inventory->CountByItemId(TAG_Test_Material), 25);
	TestEqual(TEXT("재료 무게는 12.5kg이다."), Inventory->GetTotalWeight(), 12.5f, 0.001f);

	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	const int32 RevisionBeforeOverweight = Inventory->GetRevision();
	TestTrue(TEXT("무게 한도를 넘으면 담지 않는다."),
		Inventory->ServerCreateItem(TAG_Test_Rare, 1) == EPDItemContainerResult::OverWeight);
	TestEqual(TEXT("거부되면 Revision이 그대로다."), Inventory->GetRevision(), RevisionBeforeOverweight);

	TestTrue(TEXT("재료를 쓴다."), IsSuccess(Inventory->ServerConsumeByItemId(TAG_Test_Material, 5)));
	TestEqual(TEXT("남은 재료다."), Inventory->CountByItemId(TAG_Test_Material), 20);

	FPDItemInstance Removed;
	TestTrue(TEXT("슬롯에서 꺼낸다."), IsSuccess(Inventory->ServerRemoveFromSlot(0, 3, Removed)));
	TestEqual(TEXT("꺼낸 수량이다."), Removed.Quantity, 3);

	FPDItemInstance Item;
	TestTrue(TEXT("슬롯 내용을 읽는다."), Inventory->GetItemAtSlot(0, Item));
	// 슬롯 0은 20개에서 5개를 쓰고 3개를 꺼냈다.
	TestEqual(TEXT("읽은 수량이다."), Item.Quantity, 12);
	TestFalse(TEXT("빈 슬롯은 읽지 못한다."), Inventory->GetItemAtSlot(7, Item));

	FPDItemContainerEntry BadEntry;
	BadEntry.SlotIndex = 9;
	BadEntry.Item = FPDItemInstance::MakeNew(TAG_Test_Material, 1);
	FString Error;
	const int32 RevisionBeforeRestore = Inventory->GetRevision();
	TestFalse(TEXT("잘못된 저장값은 불러오지 않는다."), Inventory->ServerRestore({ BadEntry }, Error));
	TestEqual(TEXT("불러오기에 실패하면 Revision이 그대로다."), Inventory->GetRevision(), RevisionBeforeRestore);

	// 게임 인스턴스가 없는 World에서는 카탈로그를 찾지 못한다.
	// Unloading is an atomic container command, including its ammo delivery.
	auto* AmmoDefinition=MakeDefinition(TAG_Test_Ammo,60,.01f);
	auto* AmmoTrait=NewObject<UPDItemAmmoTrait>(AmmoDefinition);AmmoTrait->Caliber=TAG_Test_Ammo;AmmoDefinition->Traits.Add(AmmoTrait);
	auto* WeaponDefinition=MakeDefinition(TAG_Test_Weapon,1,1.f,12);
	auto* Magazine=const_cast<UPDItemMagazineTrait*>(WeaponDefinition->FindTrait<UPDItemMagazineTrait>());
	Magazine->Caliber=TAG_Test_Ammo;Magazine->StartingAmmoItemId=TAG_Test_Ammo;
	auto* UnloadCatalog=NewObject<UPDItemCatalog>();FString UnloadError;
	TestTrue(TEXT("Unload fixture catalog validates"),UnloadCatalog->Initialize({AmmoDefinition,WeaponDefinition},UnloadError));
	Inventory->SetCatalogOverride(UnloadCatalog);
	auto* StoredState=FindFProperty<FStructProperty>(UPDInventoryComponent::StaticClass(),TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Inventory);
	StoredState->Container=FPDItemContainer(1,20.f);
	auto LoadedWeapon=FPDItemInstance::MakeNew(TAG_Test_Weapon,1);LoadedWeapon.LoadedAmmo=7;LoadedWeapon.LoadedAmmoItemId=TAG_Test_Ammo;
	StoredState->Container.TryAddAll(LoadedWeapon,*UnloadCatalog);
	auto Unload=MakeCommand(*Inventory,EPDInventoryCommandType::UnloadAmmo,0,INDEX_NONE);
	TestTrue(TEXT("No room rejects unloading without losing rounds"),Inventory->ServerExecuteCommand(Unload).Status==EPDInventoryCommandStatus::Rejected);
	TestEqual(TEXT("Rejected unload preserves magazine"),Inventory->GetContainer().FindBySlot(0)->LoadedAmmo,7);
	StoredState->Container=FPDItemContainer(3,20.f);StoredState->Container.TryAddAll(LoadedWeapon,*UnloadCatalog);
	TestTrue(TEXT("Unload succeeds with space"),Inventory->ServerExecuteCommand(Unload).Status==EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("Magazine empties"),Inventory->GetContainer().FindBySlot(0)->LoadedAmmo,0);
	TestEqual(TEXT("All rounds return"),Inventory->CountByItemId(TAG_Test_Ammo),7);
	Inventory->ServerExecuteCommand(Unload);TestEqual(TEXT("Replay cannot duplicate rounds"),Inventory->CountByItemId(TAG_Test_Ammo),7);
	APDPlayerState* NoCatalogState = PDCharacterTestUtils::SpawnPlayerState(World);
	UPDInventoryComponent* NoCatalog = NoCatalogState ? NoCatalogState->GetInventoryComponent() : nullptr;
	TestTrue(TEXT("카탈로그가 없으면 담지 않는다."),
		NoCatalog && NoCatalog->ServerCreateItem(TAG_Test_Material, 1) == EPDItemContainerResult::InvalidRequest);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryComponentCommandsTest,
	"PADO.Inventory.Component.Commands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryComponentCommandsTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	APDPlayerState* PlayerState = nullptr;
	UPDInventoryComponent* Inventory = SpawnInventory(World, PlayerState);
	if (!TestNotNull(TEXT("인벤토리를 만든다."), Inventory))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	Inventory->ServerCreateItem(TAG_Test_Material, 15);
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	const FGuid MaterialId = Inventory->GetContainer().FindBySlot(0)->InstanceId;

	// 옮기기
	const FPDInventoryCommand MoveCommand =
		MakeCommand(*Inventory, EPDInventoryCommandType::Move, 0, 4);
	FPDInventoryCommandResult Result = Inventory->ServerExecuteCommand(MoveCommand);
	TestTrue(TEXT("빈 슬롯으로 옮긴다."), Result.Status == EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("결과에 처리 직후 Revision이 있다."), Result.Revision, Inventory->GetRevision());
	TestTrue(TEXT("옮긴 아이템은 같은 ID다."),
		Inventory->GetContainer().FindBySlot(4)->InstanceId == MaterialId);

	Result = Inventory->ServerExecuteCommand(MoveCommand);
	TestTrue(TEXT("이미 처리된 요청을 다시 보내면 낡은 요청이다."),
		Result.Status == EPDInventoryCommandStatus::Stale);

	FPDInventoryCommand ToOccupied = MakeCommand(*Inventory, EPDInventoryCommandType::Move, 4, 1);
	ToOccupied.ExpectedTargetId.Invalidate();
	TestTrue(TEXT("빈 슬롯이라고 본 대상이 차 있으면 낡은 요청이다."),
		Inventory->ServerExecuteCommand(ToOccupied).Status == EPDInventoryCommandStatus::Stale);

	// 바꾸기
	TestTrue(TEXT("두 스택의 자리를 바꾼다."),
		Inventory->ServerExecuteCommand(MakeCommand(*Inventory, EPDInventoryCommandType::Swap, 4, 1)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("바꾼 뒤 슬롯 1이 재료다."),
		Inventory->GetContainer().FindBySlot(1)->InstanceId == MaterialId);

	// 합치기: 재료 10개를 더 만들면 슬롯 1이 20개로 차고 5개가 슬롯 0에 놓인다.
	Inventory->ServerCreateItem(TAG_Test_Material, 10);
	TestEqual(TEXT("남은 5개는 첫 빈 슬롯에 놓인다."), Inventory->GetContainer().FindBySlot(0)->Quantity, 5);
	FPDInventoryCommand WrongTarget = MakeCommand(*Inventory, EPDInventoryCommandType::Merge, 1, 0);
	WrongTarget.ExpectedTargetId = FGuid::NewGuid();
	TestTrue(TEXT("대상 ID가 다르면 낡은 요청이다."),
		Inventory->ServerExecuteCommand(WrongTarget).Status == EPDInventoryCommandStatus::Stale);
	TestTrue(TEXT("들어가는 만큼 합친다."),
		Inventory->ServerExecuteCommand(MakeCommand(*Inventory, EPDInventoryCommandType::Merge, 1, 0)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("받는 스택이 20개가 된다."), Inventory->GetContainer().FindBySlot(0)->Quantity, 20);
	TestEqual(TEXT("남은 5개는 원래 슬롯에 남는다."), Inventory->GetContainer().FindBySlot(1)->Quantity, 5);

	// 나누기
	FPDInventoryCommand WrongQuantity = MakeCommand(*Inventory, EPDInventoryCommandType::Split, 0, INDEX_NONE, 4);
	WrongQuantity.ExpectedSourceQuantity = 19;
	TestTrue(TEXT("원본 수량이 다르면 낡은 요청이다."),
		Inventory->ServerExecuteCommand(WrongQuantity).Status == EPDInventoryCommandStatus::Stale);
	TestTrue(TEXT("4개를 나눈다."),
		Inventory->ServerExecuteCommand(
			MakeCommand(*Inventory, EPDInventoryCommandType::Split, 0, INDEX_NONE, 4)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("원래 스택에 16개가 남는다."), Inventory->GetContainer().FindBySlot(0)->Quantity, 16);

	const int32 RevisionBeforeRejected = Inventory->GetRevision();
	const FPDInventoryCommandResult Rejected = Inventory->ServerExecuteCommand(
		MakeCommand(*Inventory, EPDInventoryCommandType::Split, 0, INDEX_NONE, 16));
	TestTrue(TEXT("전체 수량 나누기는 컨테이너가 거부한다."),
		Rejected.Status == EPDInventoryCommandStatus::Rejected &&
			Rejected.ContainerResult == EPDItemContainerResult::InvalidRequest);
	TestEqual(TEXT("거부되면 Revision이 그대로다."), Inventory->GetRevision(), RevisionBeforeRejected);

	APDPlayerState* NoCatalogState = PDCharacterTestUtils::SpawnPlayerState(World);
	UPDInventoryComponent* NoCatalog = NoCatalogState ? NoCatalogState->GetInventoryComponent() : nullptr;
	TestTrue(TEXT("카탈로그가 없으면 준비되지 않은 것이다."),
		NoCatalog && NoCatalog->ServerExecuteCommand(MoveCommand).Status == EPDInventoryCommandStatus::NotReady);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryCommandSubmitTest,
	"PADO.Inventory.Command.Submit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryCommandSubmitTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	APDPlayerState* PlayerState = nullptr;
	UPDInventoryComponent* Inventory = SpawnInventory(World, PlayerState);
	APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
	UPDInventoryCommandComponent* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 만든다."), Inventory) ||
		!TestNotNull(TEXT("컨트롤러에 명령 컴포넌트가 있다."), Commands))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	TestNull(TEXT("PlayerState가 없으면 대상 인벤토리가 없다."), Commands->GetTargetInventory());
	const int32 FirstRequest = Commands->SubmitCommand(FPDInventoryCommand());
	TestEqual(TEXT("PlayerState가 없어도 요청 번호는 오른다."), FirstRequest, 1);

	Controller->PlayerState = PlayerState;
	TestTrue(TEXT("컨트롤러의 PlayerState 인벤토리가 대상이다."), Commands->GetTargetInventory() == Inventory);

	Inventory->ServerCreateItem(TAG_Test_Ammo, 30);
	const FGuid AmmoId = Inventory->GetContainer().FindBySlot(0)->InstanceId;
	const int32 RevisionBefore = Inventory->GetRevision();

	// 단독 실행과 리슨 서버 호스트는 RPC 없이 바로 처리한다.
	const int32 SecondRequest =
		Commands->SubmitCommand(MakeCommand(*Inventory, EPDInventoryCommandType::Move, 0, 3));
	TestEqual(TEXT("요청 번호가 이어진다."), SecondRequest, 2);
	TestEqual(TEXT("바로 반영된다."), Inventory->GetRevision(), RevisionBefore + 1);
	TestTrue(TEXT("옮긴 탄은 같은 ID다."), Inventory->GetContainer().FindBySlot(3)->InstanceId == AmmoId);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	/** 바닥 아이템 시험용 정의와 카탈로그다. 무기는 실제 무기 태그를 써야 무기로 취급된다. */
	struct FWorldItemSet
	{
		UPDItemDefinition* Material = nullptr;
		UPDItemDefinition* Rare = nullptr;
		UPDItemDefinition* Rifle = nullptr;
		UPDItemCatalog* Catalog = nullptr;
	};

	FWorldItemSet MakeWorldItemSet()
	{
		FWorldItemSet Set;
		Set.Material = MakeDefinition(TAG_Test_Material, 20, 0.5f);
		Set.Rare = MakeDefinition(TAG_Test_Rare, 1, 3.0f);
		Set.Rifle = MakeDefinition(TAG_PD_Item_Id_Weapon_AssaultRifle, 1, 1.0f, WeaponMagazineCapacity);
		Set.Catalog = NewObject<UPDItemCatalog>(GetTransientPackage());
		FString Error;
		Set.Catalog->Initialize({ Set.Material, Set.Rare, Set.Rifle }, Error);
		return Set;
	}

	FPDItemInstance MakeInstance(FGameplayTag ItemId, int32 Quantity, int32 LoadedAmmo = 0)
	{
		FPDItemInstance Instance = FPDItemInstance::MakeNew(ItemId, Quantity);
		Instance.LoadedAmmo = LoadedAmmo;
		return Instance;
	}

	APDWorldItemActor* SpawnGroundItem(
		UWorld* World,
		const UPDItemDefinition* Definition,
		const FPDItemInstance& Instance,
		const FVector& Location = FVector::ZeroVector)
	{
		return APDWorldItemActor::SpawnFromInstance(
			World,
			APDWorldItemActor::StaticClass(),
			Definition,
			Instance,
			FTransform(Location));
	}

	/** 바닥에 놓인(없어질 예정이 아닌) 이 종류의 아이템이다. */
	TArray<APDWorldItemActor*> FindGroundItems(UWorld* World, FGameplayTag ItemId)
	{
		TArray<APDWorldItemActor*> Items;
		for (TActorIterator<APDWorldItemActor> It(World); It; ++It)
		{
			if (!It->IsActorBeingDestroyed() &&
				It->GetItemState() == EPDWorldItemState::World &&
				It->GetItemInstance().ItemId == ItemId)
			{
				Items.Add(*It);
			}
		}
		return Items;
	}

	/** 손 소켓과 시험용 카탈로그 인벤토리를 가진 플레이어 몸이다. */
	ATPSCharacterBase* SpawnPicker(UWorld* World, UPDItemCatalog* Catalog, UPDInventoryComponent*& OutInventory)
	{
		ATPSCharacterBase* Picker = PDCharacterTestUtils::SpawnPlayerCharacter(World);
		OutInventory = UPDInventoryComponent::FindForPawn(Picker);
		if (!Picker || !OutInventory || !PDCharacterTestUtils::ConfigureHolderSocket(Picker))
		{
			return nullptr;
		}
		OutInventory->SetCatalogOverride(Catalog);
		return Picker;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryWorldItemInstanceTest,
	"PADO.Inventory.World.ItemInstance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryWorldItemInstanceTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("World를 만든다."), World))
	{
		return false;
	}
	const FWorldItemSet Items = MakeWorldItemSet();

	TestTrue(TEXT("Item.Id.Weapon 아래 종류는 무기다."), Items.Rifle->IsWeapon());
	TestFalse(TEXT("재료는 무기가 아니다."), Items.Material->IsWeapon());

	// 레벨에 배치하거나 정의로 초기화한 아이템은 새 ID와 가득 찬 탄창으로 시작한다.
	APDWorldItemActor* Placed = World->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("배치할 아이템을 스폰한다."), Placed) &&
		TestTrue(TEXT("정의로 초기화한다."), Placed->InitializeItem(Items.Rifle)))
	{
		const FPDItemInstance Instance = Placed->GetItemInstance();
		TestTrue(TEXT("새 ID가 있다."), Instance.IsSet());
		TestTrue(TEXT("정의의 종류다."), Instance.ItemId == Items.Rifle->ItemId);
		TestEqual(TEXT("한 개다."), Instance.Quantity, 1);
		TestEqual(TEXT("장전 탄은 가득 찬 탄창 값이다."), Instance.LoadedAmmo, WeaponMagazineCapacity);
	}

	// 인스턴스로 만든 바닥 아이템은 ID, 수량, 장전 탄을 그대로 잇는다.
	const FPDItemInstance MaterialStack = MakeInstance(TAG_Test_Material, 15);
	const FVector DropLocation(100.0f, 0.0f, 0.0f);
	APDWorldItemActor* Dropped = SpawnGroundItem(World, Items.Material, MaterialStack, DropLocation);
	if (TestNotNull(TEXT("재료 묶음을 바닥에 만든다."), Dropped))
	{
		TestTrue(TEXT("재료 묶음의 인스턴스를 잇는다."), Dropped->GetItemInstance() == MaterialStack);
		TestTrue(TEXT("지정한 위치에 놓인다."), Dropped->GetActorLocation().Equals(DropLocation));
	}

	const FPDItemInstance UsedRifle = MakeInstance(Items.Rifle->ItemId, 1, 7);
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.Rifle, UsedRifle, FVector(0.0f, 200.0f, 0.0f));
	if (TestNotNull(TEXT("쓰던 무기를 바닥에 만든다."), Rifle))
	{
		TestEqual(TEXT("탄창은 저장된 장전 탄이다."),
			Rifle->GetMagazineComponent()->GetCurrentMagazineAmmo(), 7);
		TestTrue(TEXT("무기 인스턴스를 잇는다."), Rifle->GetItemInstance() == UsedRifle);
	}

	// 아래 넷 중 셋은 생성 뒤 인스턴스 적용에서 거부되어 오류 로그를 남긴다.
	AddExpectedErrorPlain(TEXT("인스턴스로 바닥 아이템을 만들지 못했습니다"), EAutomationExpectedErrorFlags::Contains, 3);
	TestNull(TEXT("최대 스택을 넘는 묶음은 만들지 않는다."),
		SpawnGroundItem(World, Items.Material, MakeInstance(TAG_Test_Material, 21)));
	TestNull(TEXT("정의와 종류가 다르면 만들지 않는다."),
		SpawnGroundItem(World, Items.Rare, MaterialStack));
	TestNull(TEXT("탄창보다 많은 장전 탄은 거부한다."),
		SpawnGroundItem(World, Items.Rifle, MakeInstance(Items.Rifle->ItemId, 1, WeaponMagazineCapacity + 1)));
	TestNull(TEXT("탄창이 없는 아이템의 장전 탄은 거부한다."),
		SpawnGroundItem(World, Items.Material, MakeInstance(TAG_Test_Material, 1, 1)));
	TestEqual(TEXT("만들지 못한 아이템은 바닥에 남지 않는다."),
		FindGroundItems(World, TAG_Test_Material).Num(), 1);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryWorldPickUpTest,
	"PADO.Inventory.World.PickUp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryWorldPickUpTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	// 상호작용 대상 호출은 인터페이스 이벤트라서 액터 초기화를 마친 World가 필요하다.
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FWorldItemSet Items = MakeWorldItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Picker = World ? SpawnPicker(World, Items.Catalog, Inventory) : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Picker))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDInteractionComponent* Interaction = Picker->GetInteractionComponent();
	UPDHeldItemComponent* HeldItems = Picker->GetHeldItemComponent();

	// 무기가 아닌 아이템은 손이 비어 있어도 인벤토리로 간다.
	const FPDItemInstance MaterialStack = MakeInstance(TAG_Test_Material, 15);
	APDWorldItemActor* Material = SpawnGroundItem(World, Items.Material, MaterialStack);
	TestTrue(TEXT("재료를 줍는다."), Interaction->InteractWithTarget(Material, nullptr));
	TestNull(TEXT("재료는 손에 들지 않는다."), HeldItems->GetHeldItem());
	TestEqual(TEXT("재료 15개가 담긴다."), Inventory->CountByItemId(TAG_Test_Material), 15);
	TestTrue(TEXT("바닥에 있던 ID 그대로 담긴다."),
		Inventory->GetContainer().FindByInstanceId(MaterialStack.InstanceId) != nullptr);
	TestTrue(TEXT("주운 아이템은 바닥에서 사라진다."), Material->IsActorBeingDestroyed());
	TestFalse(TEXT("사라지는 아이템은 다시 줍지 못한다."), Interaction->InteractWithTarget(Material, nullptr));

	// 무기는 장착칸으로 간다. 손이 비어 있으면 바로 든다.
	APDWorldItemActor* FirstRifle = SpawnGroundItem(
		World, Items.Rifle, MakeInstance(Items.Rifle->ItemId, 1, WeaponMagazineCapacity));
	TestTrue(TEXT("첫 무기를 줍는다."), Interaction->InteractWithTarget(FirstRifle, nullptr));
	TestTrue(TEXT("첫 무기는 손에 든다."), HeldItems->GetHeldItem() == FirstRifle);
	TestEqual(TEXT("장착한 무기는 인벤토리 슬롯을 쓰지 않는다."), Inventory->GetContainer().GetUsedSlotCount(), 1);

	APDWorldItemActor* SecondRifle = SpawnGroundItem(World, Items.Rifle, MakeInstance(Items.Rifle->ItemId, 1, 6));
	TestTrue(TEXT("두 번째 무기를 줍는다."), Interaction->InteractWithTarget(SecondRifle, nullptr));
	TestTrue(TEXT("손의 무기는 그대로다."), HeldItems->GetHeldItem() == FirstRifle);
	TestEqual(TEXT("두 번째 무기는 장착칸으로 간다."), Inventory->GetEquipment().GetUsedSlotCount(), 2);

	// 장착칸이 다 차면 무기도 인벤토리로 가고 장전 탄을 그대로 갖는다.
	const FPDItemInstance UsedRifle = MakeInstance(Items.Rifle->ItemId, 1, 5);
	APDWorldItemActor* ThirdRifle = SpawnGroundItem(World, Items.Rifle, UsedRifle);
	TestTrue(TEXT("세 번째 무기를 줍는다."), Interaction->InteractWithTarget(ThirdRifle, nullptr));
	const FPDItemInstance* StoredRifle = Inventory->GetContainer().FindByInstanceId(UsedRifle.InstanceId);
	TestTrue(TEXT("인벤토리의 무기가 장전 탄을 그대로 갖는다."), StoredRifle && StoredRifle->LoadedAmmo == 5);

	// 재료 7.5kg + 무기 1kg + 희귀 재료 9kg = 17.5kg(장착칸은 빠진다). 재료 10개(5kg)는 한도를 넘는다.
	for (int32 Count = 0; Count < 3; ++Count)
	{
		Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	}
	const FPDItemInstance HeavyStack = MakeInstance(TAG_Test_Material, 10);
	APDWorldItemActor* Heavy = SpawnGroundItem(World, Items.Material, HeavyStack);
	const int32 RevisionBeforeHeavy = Inventory->GetRevision();
	TestFalse(TEXT("묶음을 다 담지 못하면 줍지 않는다."), Interaction->InteractWithTarget(Heavy, nullptr));
	TestEqual(TEXT("거절되면 인벤토리가 그대로다."), Inventory->GetRevision(), RevisionBeforeHeavy);
	TestFalse(TEXT("거절된 아이템은 바닥에 남는다."), Heavy->IsActorBeingDestroyed());
	TestTrue(TEXT("거절된 아이템의 수량도 그대로다."), Heavy->GetItemInstance() == HeavyStack);

	// 손을 쓸 수 없으면(빈사·사망) 줍지 않는다.
	APDWorldItemActor* Light = SpawnGroundItem(World, Items.Material, MakeInstance(TAG_Test_Material, 1));
	UAbilitySystemComponent* AbilitySystem = Picker->GetAbilitySystemComponent();
	FPDInteractionContextStruct Context;
	Context.Instigator = Picker;
	if (TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		AbilitySystem->AddLooseGameplayTag(TAG_PD_State_HandsBlocked);
		TestFalse(TEXT("손을 쓸 수 없으면 줍기 대상이 아니다."), IPDInteractable::Execute_CanInteract(Light, Context));
		TestFalse(TEXT("손을 쓸 수 없으면 줍지 않는다."), Interaction->InteractWithTarget(Light, nullptr));
		AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_HandsBlocked);
	}
	TestTrue(TEXT("손이 풀리면 줍는다."), Interaction->InteractWithTarget(Light, nullptr));
	TestEqual(TEXT("같은 종류 스택에 합쳐진다."), Inventory->CountByItemId(TAG_Test_Material), 16);

	// 인벤토리가 없는 몸(AI 등)은 무기가 아닌 아이템을 줍지 않는다.
	ATPSCharacterBase* NoInventory = World->SpawnActor<ATPSCharacterBase>(FVector(0.0f, 500.0f, 0.0f), FRotator::ZeroRotator);
	if (TestNotNull(TEXT("인벤토리가 없는 몸을 만든다."), NoInventory))
	{
		FPDInteractionContextStruct NoInventoryContext;
		NoInventoryContext.Instigator = NoInventory;
		TestFalse(TEXT("담을 곳이 없으면 줍기 대상이 아니다."),
			IPDInteractable::Execute_CanInteract(Heavy, NoInventoryContext));
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryWorldDropTest,
	"PADO.Inventory.World.Drop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryWorldDropTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FWorldItemSet Items = MakeWorldItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.Catalog, Inventory) : nullptr;
	APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
	UPDInventoryCommandComponent* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("명령 컴포넌트를 가진 컨트롤러를 만든다."), Commands))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Controller->PlayerState = Body->GetPlayerState();
	Controller->SetPawn(Body);

	const FPDItemInstance MaterialStack = MakeInstance(TAG_Test_Material, 15);
	const FPDItemInstance UsedRifle = MakeInstance(Items.Rifle->ItemId, 1, 5);
	Inventory->ServerAddItem(MaterialStack);
	Inventory->ServerAddItem(UsedRifle);

	// 결과 상태는 바닥 처리기를 직접 넘겨 확인한다.
	const int32 RevisionBefore = Inventory->GetRevision();
	const FPDInventoryCommand DropFour = MakeCommand(*Inventory, EPDInventoryCommandType::Drop, 0, INDEX_NONE, 4);
	TestTrue(TEXT("바닥 처리기가 없으면 버리지 않는다."),
		Inventory->ServerExecuteCommand(DropFour).Status == EPDInventoryCommandStatus::NotAllowed);
	const FPDInventoryDropHandler Refuse = FPDInventoryDropHandler::CreateLambda(
		[](const FPDItemInstance&) { return false; });
	TestTrue(TEXT("바닥에 만들지 못하면 DropFailed다."),
		Inventory->ServerExecuteCommand(DropFour, Refuse).Status == EPDInventoryCommandStatus::DropFailed);
	TestEqual(TEXT("버리지 못하면 인벤토리가 그대로다."), Inventory->GetRevision(), RevisionBefore);
	TestEqual(TEXT("버리지 못하면 수량이 그대로다."), Inventory->CountByItemId(TAG_Test_Material), 15);

	FPDInventoryCommand StaleDrop = DropFour;
	StaleDrop.ExpectedSourceQuantity = 14;
	TestTrue(TEXT("본 수량과 다르면 낡은 요청이다."),
		Inventory->ServerExecuteCommand(StaleDrop, Refuse).Status == EPDInventoryCommandStatus::Stale);
	const FPDInventoryCommandResult DropNone = Inventory->ServerExecuteCommand(
		MakeCommand(*Inventory, EPDInventoryCommandType::Drop, 0, INDEX_NONE, 0), Refuse);
	TestTrue(TEXT("0개는 버리지 않는다."),
		DropNone.Status == EPDInventoryCommandStatus::Rejected &&
			DropNone.ContainerResult == EPDItemContainerResult::InvalidRequest);
	const FPDInventoryCommandResult DropTooMany = Inventory->ServerExecuteCommand(
		MakeCommand(*Inventory, EPDInventoryCommandType::Drop, 0, INDEX_NONE, 16), Refuse);
	TestTrue(TEXT("가진 것보다 많이 버리지 않는다."),
		DropTooMany.Status == EPDInventoryCommandStatus::Rejected &&
			DropTooMany.ContainerResult == EPDItemContainerResult::NotEnoughQuantity);

	// 명령 컴포넌트로 버리면 몸 앞 바닥에 생긴다.
	Commands->SubmitCommand(DropFour);
	TestEqual(TEXT("4개를 버리면 11개가 남는다."), Inventory->CountByItemId(TAG_Test_Material), 11);
	TArray<APDWorldItemActor*> Ground = FindGroundItems(World, TAG_Test_Material);
	if (TestEqual(TEXT("바닥에 묶음이 하나 생긴다."), Ground.Num(), 1))
	{
		const FPDItemInstance Part = Ground[0]->GetItemInstance();
		TestEqual(TEXT("버린 수량이다."), Part.Quantity, 4);
		TestTrue(TEXT("일부를 버리면 새 ID다."), Part.InstanceId != MaterialStack.InstanceId);
		const FVector Offset = Ground[0]->GetActorLocation() - Body->GetActorLocation();
		TestTrue(TEXT("몸 앞에 놓인다."), FVector::DotProduct(Offset, Body->GetActorForwardVector()) > 0.0f);
		Ground[0]->Destroy();
	}

	Commands->SubmitCommand(MakeCommand(*Inventory, EPDInventoryCommandType::Drop, 0, INDEX_NONE, 11));
	TestNull(TEXT("전부 버리면 슬롯이 빈다."), Inventory->GetContainer().FindBySlot(0));
	Ground = FindGroundItems(World, TAG_Test_Material);
	APDWorldItemActor* Whole = Ground.Num() == 1 ? Ground[0] : nullptr;
	TestTrue(TEXT("전부 버리면 원래 ID를 잇는다."),
		Whole && Whole->GetItemInstance().InstanceId == MaterialStack.InstanceId &&
			Whole->GetItemInstance().Quantity == 11);

	// 무기는 장전 탄을 그대로 갖고 나오고, 다시 들어도 그대로다.
	Commands->SubmitCommand(MakeCommand(*Inventory, EPDInventoryCommandType::Drop, 1, INDEX_NONE, 1));
	TArray<APDWorldItemActor*> Rifles = FindGroundItems(World, Items.Rifle->ItemId);
	if (TestEqual(TEXT("무기가 바닥에 나온다."), Rifles.Num(), 1))
	{
		TestTrue(TEXT("무기는 원래 ID다."), Rifles[0]->GetItemInstance().InstanceId == UsedRifle.InstanceId);
		TestEqual(TEXT("바닥의 무기가 장전 탄을 갖는다."), Rifles[0]->GetItemInstance().LoadedAmmo, 5);
		TestTrue(TEXT("버린 무기를 손에 든다."), Body->GetHeldItemComponent()->TryPickUp(Rifles[0]));
		TestEqual(TEXT("손에 든 무기도 장전 탄이 그대로다."),
			Rifles[0]->GetMagazineComponent()->GetCurrentMagazineAmmo(), 5);
	}

	// 다시 주우면 같은 ID로 돌아온다.
	if (Whole)
	{
		TestTrue(TEXT("버린 재료를 다시 줍는다."),
			Body->GetInteractionComponent()->InteractWithTarget(Whole, nullptr));
		TestTrue(TEXT("다시 주운 재료는 같은 ID다."),
			Inventory->GetContainer().FindByInstanceId(MaterialStack.InstanceId) != nullptr);
	}

	// 손을 쓸 수 없거나 몸이 없으면 버리지 않는다.
	const int32 SlotOfMaterial = 0;
	UAbilitySystemComponent* AbilitySystem = Body->GetAbilitySystemComponent();
	if (TestNotNull(TEXT("ASC가 있다."), AbilitySystem) &&
		TestNotNull(TEXT("재료가 첫 슬롯에 있다."), Inventory->GetContainer().FindBySlot(SlotOfMaterial)))
	{
		const FPDInventoryCommand DropOne =
			MakeCommand(*Inventory, EPDInventoryCommandType::Drop, SlotOfMaterial, INDEX_NONE, 1);
		const int32 RevisionBeforeBlocked = Inventory->GetRevision();
		AbilitySystem->AddLooseGameplayTag(TAG_PD_State_HandsBlocked);
		Commands->SubmitCommand(DropOne);
		AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_HandsBlocked);
		TestEqual(TEXT("손을 쓸 수 없으면 버리지 않는다."), Inventory->GetRevision(), RevisionBeforeBlocked);

		Controller->SetPawn(nullptr);
		Commands->SubmitCommand(DropOne);
		TestEqual(TEXT("몸이 없으면 버리지 않는다."), Inventory->GetRevision(), RevisionBeforeBlocked);
		TestEqual(TEXT("버리지 못한 아이템은 바닥에 생기지 않는다."),
			FindGroundItems(World, TAG_Test_Material).Num(), 0);
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	/** 장착칸이 걸린 요청이다. 원본·대상이 어느 쪽(인벤토리·장착칸)인지는 종류가 정한다. */
	FPDInventoryCommand MakeEquipmentCommand(
		const UPDInventoryComponent& Inventory,
		EPDInventoryCommandType Type,
		int32 SourceSlot,
		int32 TargetSlot = INDEX_NONE)
	{
		const bool bSourceIsEquipment = Type != EPDInventoryCommandType::Equip;
		const bool bTargetIsEquipment =
			Type == EPDInventoryCommandType::Equip || Type == EPDInventoryCommandType::MoveEquipment;
		const FPDItemContainer& SourceContainer = bSourceIsEquipment ? Inventory.GetEquipment() : Inventory.GetContainer();
		const FPDItemContainer& TargetContainer = bTargetIsEquipment ? Inventory.GetEquipment() : Inventory.GetContainer();

		FPDInventoryCommand Command;
		Command.Type = Type;
		Command.SourceSlot = SourceSlot;
		Command.TargetSlot = TargetSlot;
		if (const FPDItemInstance* Source = SourceContainer.FindBySlot(SourceSlot))
		{
			Command.ExpectedSourceId = Source->InstanceId;
			Command.ExpectedSourceQuantity = Source->Quantity;
		}
		if (const FPDItemInstance* Target = TargetContainer.FindBySlot(TargetSlot))
		{
			Command.ExpectedTargetId = Target->InstanceId;
		}
		return Command;
	}

	/** 손에 든 무기의 인스턴스 ID다. 빈손이면 무효다. */
	FGuid HeldInstanceId(const UPDHeldItemComponent& Hand)
	{
		const APDWorldItemActor* Held = Hand.GetHeldItem();
		return Held ? Held->GetItemInstance().InstanceId : FGuid();
	}

	int32 EquippedAmmo(const UPDInventoryComponent& Inventory, int32 EquipmentSlot)
	{
		const FPDItemInstance* Item = Inventory.GetEquipment().FindBySlot(EquipmentSlot);
		return Item ? Item->LoadedAmmo : INDEX_NONE;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryEquipmentPickUpAndSelectTest,
	"PADO.Inventory.Equipment.PickUpAndSelect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryEquipmentPickUpAndSelectTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FWorldItemSet Items = MakeWorldItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.Catalog, Inventory) : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDInteractionComponent* Interaction = Body->GetInteractionComponent();
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	const FGameplayTag RifleId = Items.Rifle->ItemId;

	// 빈손이면 첫 무기는 첫 장착칸에 들어가고 바닥의 액터를 그대로 든다.
	const FPDItemInstance First = MakeInstance(RifleId, 1, 7);
	APDWorldItemActor* FirstActor = SpawnGroundItem(World, Items.Rifle, First);
	TestTrue(TEXT("첫 무기를 줍는다."), Interaction->InteractWithTarget(FirstActor, nullptr));
	TestTrue(TEXT("바닥의 액터를 그대로 든다."), Hand->GetHeldItem() == FirstActor);
	TestEqual(TEXT("첫 장착칸을 고른다."), Inventory->GetSelectedEquipmentSlot(), 0);
	TestTrue(TEXT("첫 장착칸에 같은 ID로 들어간다."),
		Inventory->GetEquipment().FindBySlot(0) && Inventory->GetEquipment().FindBySlot(0)->InstanceId == First.InstanceId);
	TestEqual(TEXT("장착칸은 인벤토리 슬롯을 쓰지 않는다."), Inventory->GetContainer().GetUsedSlotCount(), 0);
	TestEqual(TEXT("장착칸은 무게에서 빠진다."), Inventory->GetTotalWeight(), 0.0f, 0.001f);

	// 손이 차 있으면 다음 무기는 빈 장착칸에 들어가고 손은 그대로다.
	const FPDItemInstance Second = MakeInstance(RifleId, 1, 3);
	APDWorldItemActor* SecondActor = SpawnGroundItem(World, Items.Rifle, Second);
	TestTrue(TEXT("두 번째 무기를 줍는다."), Interaction->InteractWithTarget(SecondActor, nullptr));
	TestTrue(TEXT("손의 무기는 그대로다."), Hand->GetHeldItem() == FirstActor);
	TestTrue(TEXT("두 번째 무기는 바닥에서 사라진다."), SecondActor->IsActorBeingDestroyed());
	TestTrue(TEXT("두 번째 장착칸에 들어간다."),
		Inventory->GetEquipment().FindBySlot(1) && Inventory->GetEquipment().FindBySlot(1)->InstanceId == Second.InstanceId);
	TestEqual(TEXT("선택은 그대로다."), Inventory->GetSelectedEquipmentSlot(), 0);

	// 손에 든 무기의 탄 변화가 장착칸에 바로 적힌다.
	UPDWeaponMagazineComponent* FirstMagazine = FirstActor->GetMagazineComponent();
	if (TestNotNull(TEXT("첫 무기에 탄창이 있다."), FirstMagazine))
	{
		FirstMagazine->TryConsumeRound();
		FirstMagazine->TryConsumeRound();
	}
	TestEqual(TEXT("쏜 만큼 장착칸의 장전 탄이 준다."), EquippedAmmo(*Inventory, 0), 5);

	// 두 번째 칸을 고르면 첫 무기를 넣고(액터를 없애고) 두 번째 무기를 만들어 든다.
	TestTrue(TEXT("두 번째 칸을 고른다."), Inventory->ServerSelectEquipmentSlot(1));
	TestTrue(TEXT("두 번째 무기를 든다."), HeldInstanceId(*Hand) == Second.InstanceId);
	TestTrue(TEXT("넣은 무기의 액터는 없어진다."), FirstActor->IsActorBeingDestroyed());
	TestEqual(TEXT("넣은 무기는 장전 탄을 장착칸에 남긴다."), EquippedAmmo(*Inventory, 0), 5);
	const APDWorldItemActor* SecondHeld = Hand->GetHeldItem();
	TestEqual(TEXT("꺼낸 무기는 저장된 장전 탄을 갖는다."),
		SecondHeld && SecondHeld->GetMagazineComponent() ? SecondHeld->GetMagazineComponent()->GetCurrentMagazineAmmo() : -1, 3);

	// 이미 든 칸은 아무것도 바꾸지 않는다.
	TestFalse(TEXT("같은 칸을 다시 고르면 아무것도 하지 않는다."), Inventory->ServerSelectEquipmentSlot(1));
	TestTrue(TEXT("손의 무기도 그대로다."), Hand->GetHeldItem() == SecondHeld);

	// 첫 칸으로 돌아오면 남긴 장전 탄 그대로다.
	TestTrue(TEXT("첫 칸으로 돌아온다."), Inventory->ServerSelectEquipmentSlot(0));
	APDWorldItemActor* FirstAgain = Hand->GetHeldItem();
	TestTrue(TEXT("첫 무기를 다시 든다."), HeldInstanceId(*Hand) == First.InstanceId);
	TestEqual(TEXT("다시 든 무기는 남긴 장전 탄이다."),
		FirstAgain && FirstAgain->GetMagazineComponent() ? FirstAgain->GetMagazineComponent()->GetCurrentMagazineAmmo() : -1, 5);

	// 손을 쓸 수 없으면(빈사·사망) 바꾸지 않는다.
	UAbilitySystemComponent* AbilitySystem = Body->GetAbilitySystemComponent();
	if (TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		AbilitySystem->AddLooseGameplayTag(TAG_PD_State_HandsBlocked);
		TestFalse(TEXT("손을 쓸 수 없으면 바꾸지 않는다."), Inventory->ServerSelectEquipmentSlot(1));
		AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_HandsBlocked);
	}

	// 손의 무기를 내려놓으면 장착칸에서 빠지고 무기는 바닥에 장전 탄을 갖고 놓인다.
	TestTrue(TEXT("손의 무기를 내려놓는다."), Hand->DropHeldItemUsingSettings(FVector::ZeroVector));
	TestNull(TEXT("내려놓은 무기는 장착칸에서 빠진다."), Inventory->GetEquipment().FindBySlot(0));
	TestEqual(TEXT("선택이 풀린다."), Inventory->GetSelectedEquipmentSlot(), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("바닥의 무기가 장전 탄을 갖는다."),
		FirstAgain && FirstAgain->GetItemState() == EPDWorldItemState::World &&
			FirstAgain->GetItemInstance().LoadedAmmo == 5);
	TestFalse(TEXT("빈 칸은 고를 수 없다."), Inventory->ServerSelectEquipmentSlot(0));

	// 다시 주우면 빈 첫 칸에 들어가고, 손이 비어 있으므로 바로 든다.
	TestTrue(TEXT("내려놓은 무기를 다시 줍는다."), Interaction->InteractWithTarget(FirstAgain, nullptr));
	TestTrue(TEXT("다시 주운 무기를 든다."), Hand->GetHeldItem() == FirstAgain);
	TestEqual(TEXT("빈 첫 칸을 고른다."), Inventory->GetSelectedEquipmentSlot(), 0);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	/** 기존 판정 API의 허용/거절을 재현한다. 실제 준비 상태 전환 구현은 건드리지 않는다. */
	void SetExchangeAllowed(APDStationGameState& Station, APlayerState* Player, bool bAllowed, APlayerState* Guest = nullptr)
	{
		const FStructProperty* Property = FindFProperty<FStructProperty>(
			APDStationGameState::StaticClass(), TEXT("Snapshot"));
		check(Property);
		FPDStationSnapshot* Snapshot = Property->ContainerPtrToValuePtr<FPDStationSnapshot>(&Station);
		Snapshot->Phase = bAllowed ? EPDStationPhase::StationOpen : EPDStationPhase::Closing;
		Snapshot->Participants.Reset();
		Snapshot->Participants.AddDefaulted_GetRef().PlayerState = Player;
		if (Guest) Snapshot->Participants.AddDefaulted_GetRef().PlayerState = Guest;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryExchangeDropGuardTest,
	"PADO.Inventory.Exchange.DropGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryExchangeDropGuardTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FWorldItemSet Items = MakeWorldItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.Catalog, Inventory) : nullptr;
	APDStationGameState* Station = World ? World->SpawnActor<APDStationGameState>() : nullptr;
	APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
	if (!TestNotNull(TEXT("몸을 만든다."), Body) ||
		!TestNotNull(TEXT("정거장 상태를 만든다."), Station) ||
		!TestNotNull(TEXT("명령 컨트롤러를 만든다."), Controller))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	World->SetGameState(Station);
	Controller->PlayerState = Body->GetPlayerState();
	Controller->SetPawn(Body);
	SetExchangeAllowed(*Station, Body->GetPlayerState(), true);
	UPDInventoryCommandComponent* Commands = Controller->GetInventoryCommandComponent();
	UPDLootContainerComponent* Trash = Station->GetStationTrash();
	Trash->SetCatalogOverride(Items.Catalog);
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	UPDInteractionComponent* Interaction = Body->GetInteractionComponent();
	const FPDItemInstance Material = MakeInstance(TAG_Test_Material, 15);
	const FPDItemInstance First = MakeInstance(Items.Rifle->ItemId, 1, 7);
	const FPDItemInstance Second = MakeInstance(Items.Rifle->ItemId, 1, 3);
	Inventory->ServerAddItem(Material);
	TestTrue(TEXT("첫 무기를 줍는다."), Interaction->InteractWithTarget(
		SpawnGroundItem(World, Items.Rifle, First), nullptr));
	TestTrue(TEXT("두 번째 무기를 줍는다."), Interaction->InteractWithTarget(
		SpawnGroundItem(World, Items.Rifle, Second), nullptr));
	SetExchangeAllowed(*Station, Body->GetPlayerState(), false);
	TestFalse(TEXT("기존 API가 교환을 거절한다."), Station->CanExchangeItems(Body->GetPlayerState()));

	int32 SpawnCalls = 0;
	const FPDInventoryDropHandler DropToGround = FPDInventoryDropHandler::CreateLambda(
		[World, &Items, &SpawnCalls](const FPDItemInstance& Item)
		{
			++SpawnCalls;
			return SpawnGroundItem(World, Items.Catalog->FindDefinition(Item.ItemId), Item) != nullptr;
		});
	const int32 RevisionBefore = Inventory->GetRevision();
	const APDWorldItemActor* HeldBefore = Hand->GetHeldItem();
	const FPDInventoryCommand DropMaterial = MakeCommand(
		*Inventory, EPDInventoryCommandType::Drop, 0, INDEX_NONE, 4);
	TestTrue(TEXT("인벤토리 버리기를 거절한다."),
		Inventory->ServerExecuteCommand(DropMaterial, DropToGround).Status == EPDInventoryCommandStatus::NotAllowed);
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		TestTrue(TEXT("손에 든 칸과 나머지 장착칸의 버리기를 모두 거절한다."),
			Inventory->ServerExecuteCommand(MakeEquipmentCommand(
				*Inventory, EPDInventoryCommandType::DropEquipment, Slot), DropToGround).Status ==
				EPDInventoryCommandStatus::NotAllowed);
	}
	TestFalse(TEXT("손 버리기 확정을 거절한다."), Hand->DropHeldItemUsingSettings(FVector::ZeroVector));
	Body->DropHeldItem();
	Commands->SubmitCommand(DropMaterial);
	Commands->RequestOpenStationTrash();
	TestNull(TEXT("잠긴 정거장에서는 휴지통을 열 수 없다."), Commands->GetOpenedContainer());
	TestTrue(TEXT("거절한 물품은 휴지통에도 생기지 않는다."), Trash->GetContainer().IsEmpty());
	TestEqual(TEXT("거절하면 바닥 생성 처리기를 호출하지 않는다."), SpawnCalls, 0);
	TestEqual(TEXT("거절하면 Revision이 그대로다."), Inventory->GetRevision(), RevisionBefore);
	TestTrue(TEXT("재료 ID와 수량이 그대로다."),
		Inventory->GetContainer().FindBySlot(0) && *Inventory->GetContainer().FindBySlot(0) == Material);
	TestTrue(TEXT("손의 액터가 그대로다."), Hand->GetHeldItem() == HeldBefore);
	TestTrue(TEXT("장착 무기 ID와 잔탄이 그대로다."),
		Inventory->GetEquipment().FindBySlot(0) && *Inventory->GetEquipment().FindBySlot(0) == First &&
		Inventory->GetEquipment().FindBySlot(1) && *Inventory->GetEquipment().FindBySlot(1) == Second);
	TestEqual(TEXT("바닥에 재료가 생기지 않는다."), FindGroundItems(World, Material.ItemId).Num(), 0);
	TestEqual(TEXT("바닥에 무기가 생기지 않는다."), FindGroundItems(World, First.ItemId).Num(), 0);

	TestTrue(TEXT("교환 금지 중에도 인벤토리 정리는 된다."),
		Inventory->ServerExecuteCommand(MakeCommand(*Inventory, EPDInventoryCommandType::Move, 0, 5)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("이미 가진 다른 장착 무기를 손에 꺼낼 수 있다."), Inventory->ServerSelectEquipmentSlot(1));
	TestTrue(TEXT("선택한 무기 ID를 유지한다."), HeldInstanceId(*Hand) == Second.InstanceId);

	SetExchangeAllowed(*Station, Body->GetPlayerState(), true);
	Commands->SubmitCommand(MakeCommand(*Inventory, EPDInventoryCommandType::Drop, 5, INDEX_NONE, 4));
	TestEqual(TEXT("버린 수량만 줄어든다."), Inventory->CountByItemId(Material.ItemId), 11);
	TestEqual(TEXT("공용 휴지통은 100칸이다."), Trash->GetContainer().GetSlotCapacity(), 100);
	const FPDItemInstance* Trashed = Trash->GetContainer().FindBySlot(0);
	TestTrue(TEXT("상자를 열지 않아도 지정 수량이 휴지통에 들어간다."),
		Trashed && Trashed->ItemId == Material.ItemId && Trashed->Quantity == 4);
	TestEqual(TEXT("일반 인벤토리에서 버린 물품은 바닥에 생기지 않는다."),
		FindGroundItems(World, Material.ItemId).Num(), 0);
	Commands->RequestOpenStationTrash();
	TestTrue(TEXT("휴지통을 메뉴에서 열면 바로 물품을 볼 수 있다."),
		Commands->GetOpenedContainer() == Trash && Trashed &&
		Trash->IsRevealedFor(Body->GetPlayerState(), Trashed->InstanceId));

	UPDInventoryComponent* GuestInventory = nullptr;
	ATPSCharacterBase* GuestBody = SpawnPicker(World, Items.Catalog, GuestInventory);
	APDPlayerController* Guest = World->SpawnActor<APDPlayerController>();
	if (Trashed && TestNotNull(TEXT("다른 참가자의 몸을 만든다."), GuestBody) &&
		TestNotNull(TEXT("다른 참가자의 컨트롤러를 만든다."), Guest))
	{
		Guest->PlayerState = GuestBody->GetPlayerState();
		Guest->SetPawn(GuestBody);
		SetExchangeAllowed(*Station, Body->GetPlayerState(), true, Guest->PlayerState);
		UPDInventoryCommandComponent* GuestCommands = Guest->GetInventoryCommandComponent();
		GuestCommands->RequestOpenStationTrash();
		TestTrue(TEXT("파티원도 같은 휴지통을 연다."), GuestCommands->GetOpenedContainer() == Trash);
		FPDInventoryCommand Take;
		Take.Type = EPDInventoryCommandType::TakeFromContainer;
		Take.SourceSlot = 0;
		Take.ExpectedSourceId = Trashed->InstanceId;
		Take.ExpectedSourceQuantity = Trashed->Quantity;
		GuestCommands->SubmitCommand(Take);
		Commands->SubmitCommand(Take);
		TestEqual(TEXT("먼저 요청한 파티원만 가져간다."), GuestInventory->CountByItemId(Material.ItemId), 4);
		TestEqual(TEXT("늦은 요청으로 물품이 복제되지 않는다."), Inventory->CountByItemId(Material.ItemId), 11);
		TestTrue(TEXT("가져간 묶음은 공용함에서 사라진다."), Trash->GetContainer().IsEmpty());
	}

	FPDItemContainer FullTrash = Trash->GetContainer();
	while (FullTrash.GetUsedSlotCount() < FullTrash.GetSlotCapacity())
	{
		if (FullTrash.TryAddAll(MakeInstance(TAG_Test_Rare, 1), *Items.Catalog) != EPDItemContainerResult::Success) break;
	}
	TestEqual(TEXT("무게 제한 없이 100칸을 모두 채운다."), FullTrash.GetUsedSlotCount(), 100);
	Trash->ServerCommitContainer(MoveTemp(FullTrash));
	Inventory->ServerAddItem(MakeInstance(TAG_Test_Rare, 1));
	const int32 BeforeFullDrop = Inventory->GetRevision();
	Commands->SubmitCommand(MakeCommand(*Inventory, EPDInventoryCommandType::Drop, 0, INDEX_NONE, 1));
	TestEqual(TEXT("가득 찬 휴지통에 버리면 인벤토리가 바뀌지 않는다."), Inventory->GetRevision(), BeforeFullDrop);
	TestEqual(TEXT("공간이 없으면 물품을 소유한 채로 남는다."), Inventory->CountByItemId(TAG_Test_Rare), 1);
	TestEqual(TEXT("공간이 없을 때 바닥에 물품을 만들지 않는다."), FindGroundItems(World, TAG_Test_Rare).Num(), 0);

	TestTrue(TEXT("휴지통이 가득 차면 장착 무기도 그대로 둔다."), Inventory->ServerExecuteCommand(
		MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::DropEquipment, 0), DropToGround).Status ==
			EPDInventoryCommandStatus::StationTrashFull);
	Body->DropHeldItem();
	TestTrue(TEXT("휴지통이 가득 차면 손의 무기도 그대로다."), Hand->HasHeldItem());
	TestEqual(TEXT("정거장 버리기는 바닥 처리기를 호출하지 않는다."), SpawnCalls, 0);
	Trash->ServerCommitContainer(FPDItemContainer(100, FPDItemContainer::UnlimitedWeight));
	Commands->SubmitCommand(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::DropEquipment, 0));
	Body->DropHeldItem();
	TestFalse(TEXT("허용된 손 버리기는 손을 비운다."), Hand->HasHeldItem());
	TestTrue(TEXT("버린 장착칸을 비운다."), Inventory->GetEquipment().IsEmpty());
	const TArray<APDWorldItemActor*> GroundWeapons = FindGroundItems(World, First.ItemId);
	TestEqual(TEXT("정거장 무기는 바닥에 생기지 않는다."), GroundWeapons.Num(), 0);
	TestTrue(TEXT("버린 무기의 ID와 잔탄을 보존한다."),
		Trash->GetContainer().FindByInstanceId(First.InstanceId) && *Trash->GetContainer().FindByInstanceId(First.InstanceId) == First &&
		Trash->GetContainer().FindByInstanceId(Second.InstanceId) && *Trash->GetContainer().FindByInstanceId(Second.InstanceId) == Second);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryExchangePickupGuardTest,
	"PADO.Inventory.Exchange.PickupGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryExchangePickupGuardTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FWorldItemSet Items = MakeWorldItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.Catalog, Inventory) : nullptr;
	APDStationGameState* Station = World ? World->SpawnActor<APDStationGameState>() : nullptr;
	if (!TestNotNull(TEXT("몸을 만든다."), Body) || !TestNotNull(TEXT("정거장 상태를 만든다."), Station))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	World->SetGameState(Station);
	SetExchangeAllowed(*Station, Body->GetPlayerState(), false);
	UPDInteractionComponent* Interaction = Body->GetInteractionComponent();
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	const FPDItemInstance Material = MakeInstance(TAG_Test_Material, 5);
	const FPDItemInstance Rifle = MakeInstance(Items.Rifle->ItemId, 1, 3);
	APDWorldItemActor* MaterialActor = SpawnGroundItem(World, Items.Material, Material, FVector(100, 0, 0));
	APDWorldItemActor* RifleActor = SpawnGroundItem(World, Items.Rifle, Rifle, FVector(0, 100, 0));
	if (!TestNotNull(TEXT("재료를 생성한다."), MaterialActor) || !TestNotNull(TEXT("무기를 생성한다."), RifleActor))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	TestTrue(TEXT("일반 서버 지급은 교환 금지와 별개다."),
		Inventory->ServerCreateItem(TAG_Test_Rare, 1) == EPDItemContainerResult::Success);
	const int32 RevisionBefore = Inventory->GetRevision();
	FPDInteractionContextStruct Context;
	Context.Instigator = Body;
	TestFalse(TEXT("재료가 줍기 후보에서 빠진다."), IPDInteractable::Execute_CanInteract(MaterialActor, Context));
	TestFalse(TEXT("무기가 줍기 후보에서 빠진다."), IPDInteractable::Execute_CanInteract(RifleActor, Context));
	TestFalse(TEXT("서버 재료 줍기를 거절한다."), Interaction->InteractWithTarget(MaterialActor, nullptr));
	TestFalse(TEXT("서버 무기 줍기를 거절한다."), Interaction->InteractWithTarget(RifleActor, nullptr));
	TestFalse(TEXT("직접 상호작용으로도 재료를 주울 수 없다."), IPDInteractable::Execute_Interact(MaterialActor, Context));
	TestFalse(TEXT("직접 상호작용으로도 무기를 주울 수 없다."), IPDInteractable::Execute_Interact(RifleActor, Context));
	bool bHeld = true;
	TestTrue(TEXT("무기 줍기 서버 API도 거절한다."),
		Inventory->ServerPickUpWorldItem(*RifleActor, *Hand, bHeld) == EPDItemContainerResult::InvalidRequest);
	TestFalse(TEXT("거절된 무기는 들지 않았다."), bHeld);
	TestEqual(TEXT("거절하면 Revision이 그대로다."), Inventory->GetRevision(), RevisionBefore);
	TestTrue(TEXT("바닥 재료를 보존한다."), MaterialActor->CanBePickedUp() && MaterialActor->GetItemInstance() == Material);
	TestTrue(TEXT("바닥 무기와 잔탄을 보존한다."), RifleActor->CanBePickedUp() && RifleActor->GetItemInstance() == Rifle);
	TestTrue(TEXT("장착칸은 비어 있다."), Inventory->GetEquipment().IsEmpty());
	TestFalse(TEXT("손은 비어 있다."), Hand->HasHeldItem());

	SetExchangeAllowed(*Station, Body->GetPlayerState(), true);
	TestTrue(TEXT("다시 허용되면 같은 재료를 줍는다."), Interaction->InteractWithTarget(MaterialActor, nullptr));
	TestEqual(TEXT("묶음 전체를 담았다."), Inventory->CountByItemId(Material.ItemId), 5);
	TestTrue(TEXT("같은 무기를 줍는다."), Interaction->InteractWithTarget(RifleActor, nullptr));
	TestTrue(TEXT("무기의 ID와 잔탄을 유지한다."), Hand->GetHeldItem() == RifleActor && RifleActor->GetItemInstance() == Rifle);

	SetExchangeAllowed(*Station, Body->GetPlayerState(), false);
	APDRaidGameState* Raid = World->SpawnActor<APDRaidGameState>();
	if (TestNotNull(TEXT("레이드 상태를 만든다."), Raid))
	{
		World->SetGameState(Raid);
		APDWorldItemActor* RaidMaterial = SpawnGroundItem(World, Items.Material, MakeInstance(Material.ItemId, 2));
		TestTrue(TEXT("레이드에서는 정거장 판정 때문에 줍기가 막히지 않는다."),
			Interaction->InteractWithTarget(RaidMaterial, nullptr));
		TestEqual(TEXT("레이드에서 주운 수량을 반영한다."), Inventory->CountByItemId(Material.ItemId), 7);
		TestTrue(TEXT("레이드에서는 손 버리기도 된다."), Hand->DropHeldItemUsingSettings(FVector::ZeroVector));
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryEquipmentCommandsTest,
	"PADO.Inventory.Equipment.Commands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryEquipmentCommandsTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FWorldItemSet Items = MakeWorldItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.Catalog, Inventory) : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	const FGameplayTag RifleId = Items.Rifle->ItemId;
	const FPDInventoryDropHandler DropToGround = FPDInventoryDropHandler::CreateLambda(
		[World, &Items](const FPDItemInstance& Item)
		{
			return SpawnGroundItem(World, Items.Rifle, Item, FVector(300.0f, 0.0f, 0.0f)) != nullptr;
		});
	auto Execute = [Inventory, &DropToGround](const FPDInventoryCommand& Command)
	{
		return Inventory->ServerExecuteCommand(Command, DropToGround);
	};

	const FPDItemInstance RifleC = MakeInstance(RifleId, 1, 9);
	Inventory->ServerAddItem(RifleC);
	Inventory->ServerAddItem(MakeInstance(TAG_Test_Material, 5));

	// 무기가 아니면 장착칸에 넣지 않는다.
	const FPDInventoryCommandResult NotWeapon =
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Equip, 1, 0));
	TestTrue(TEXT("무기가 아니면 장착을 거부한다."),
		NotWeapon.Status == EPDInventoryCommandStatus::Rejected &&
			NotWeapon.ContainerResult == EPDItemContainerResult::InvalidRequest);

	// 빈손이면 장착한 무기를 바로 든다.
	TestTrue(TEXT("인벤토리의 무기를 첫 칸에 장착한다."),
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Equip, 0, 0)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestNull(TEXT("인벤토리 슬롯이 빈다."), Inventory->GetContainer().FindBySlot(0));
	TestEqual(TEXT("빈손이면 장착한 칸을 고른다."), Inventory->GetSelectedEquipmentSlot(), 0);
	TestTrue(TEXT("장착한 무기를 든다."), HeldInstanceId(*Hand) == RifleC.InstanceId);
	APDWorldItemActor* HeldC = Hand->GetHeldItem();
	if (TestNotNull(TEXT("손에 무기가 있다."), HeldC))
	{
		TestEqual(TEXT("든 무기는 저장된 장전 탄이다."), HeldC->GetMagazineComponent()->GetCurrentMagazineAmmo(), 9);
		HeldC->GetMagazineComponent()->TryConsumeRound();
	}

	// 손에 든 칸에 다른 무기를 넣으면 맞바꾸고, 새 무기를 손에 든다.
	const FPDItemInstance RifleD = MakeInstance(RifleId, 1, 2);
	Inventory->ServerAddItem(RifleD);
	int32 SlotOfD = INDEX_NONE;
	Inventory->GetContainer().FindByInstanceId(RifleD.InstanceId, &SlotOfD);
	FPDInventoryCommand WrongTarget = MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Equip, SlotOfD, 0);
	WrongTarget.ExpectedTargetId.Invalidate();
	TestTrue(TEXT("빈 칸이라고 본 장착칸이 차 있으면 낡은 요청이다."),
		Execute(WrongTarget).Status == EPDInventoryCommandStatus::Stale);
	TestTrue(TEXT("손에 든 칸에 다른 무기를 넣는다."),
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Equip, SlotOfD, 0)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("새 무기를 든다."), HeldInstanceId(*Hand) == RifleD.InstanceId);
	TestTrue(TEXT("빠진 무기의 액터는 없어진다."), HeldC && HeldC->IsActorBeingDestroyed());
	const FPDItemInstance* ReturnedC = Inventory->GetContainer().FindByInstanceId(RifleC.InstanceId);
	TestTrue(TEXT("빠진 무기는 비게 된 인벤토리 슬롯으로 가고 쏜 뒤의 장전 탄을 갖는다."),
		ReturnedC && ReturnedC->LoadedAmmo == 8 && Inventory->GetContainer().FindBySlot(SlotOfD) == ReturnedC);

	// 장착칸끼리 옮기면 선택이 무기를 따라가고 손은 그대로다.
	const APDWorldItemActor* HeldD = Hand->GetHeldItem();
	TestTrue(TEXT("첫 칸의 무기를 두 번째 칸으로 옮긴다."),
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::MoveEquipment, 0, 1)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("선택이 무기를 따라간다."), Inventory->GetSelectedEquipmentSlot(), 1);
	TestTrue(TEXT("손의 무기는 그대로다."), Hand->GetHeldItem() == HeldD);

	// 손에 든 무기를 해제하면 인벤토리로 가고 손이 빈다.
	TestTrue(TEXT("손에 든 무기를 해제한다."),
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Unequip, 1)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestNull(TEXT("손이 빈다."), Hand->GetHeldItem());
	TestEqual(TEXT("선택이 풀린다."), Inventory->GetSelectedEquipmentSlot(), static_cast<int32>(INDEX_NONE));
	const FPDItemInstance* ReturnedD = Inventory->GetContainer().FindByInstanceId(RifleD.InstanceId);
	TestTrue(TEXT("해제한 무기가 인벤토리에 장전 탄을 갖고 있다."), ReturnedD && ReturnedD->LoadedAmmo == 2);

	// 다시 C를 장착해 든다. 인벤토리를 20kg로 채우면 해제를 거절하고 장착을 유지한다.
	int32 SlotOfC = INDEX_NONE;
	Inventory->GetContainer().FindByInstanceId(RifleC.InstanceId, &SlotOfC);
	Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Equip, SlotOfC, 0));
	for (int32 Count = 0; Count < 5; ++Count)
	{
		Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	}
	Inventory->ServerCreateItem(TAG_Test_Material, 3);
	TestEqual(TEXT("인벤토리가 20kg다."), Inventory->GetTotalWeight(), 20.0f, 0.001f);
	const FPDInventoryCommandResult OverWeight =
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Unequip, 0));
	TestTrue(TEXT("무게가 넘으면 해제를 거절한다."),
		OverWeight.Status == EPDInventoryCommandStatus::Rejected &&
			OverWeight.ContainerResult == EPDItemContainerResult::OverWeight);
	TestTrue(TEXT("거절되면 장착과 손을 유지한다."),
		Inventory->GetSelectedEquipmentSlot() == 0 && HeldInstanceId(*Hand) == RifleC.InstanceId);

	// 손에 들지 않은 칸의 무기를 버리면 바닥에 생긴다.
	int32 SlotOfDAgain = INDEX_NONE;
	Inventory->GetContainer().FindByInstanceId(RifleD.InstanceId, &SlotOfDAgain);
	TestTrue(TEXT("D를 두 번째 칸에 장착한다."),
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Equip, SlotOfDAgain, 1)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("손이 차 있으면 선택은 그대로다."), Inventory->GetSelectedEquipmentSlot(), 0);
	TestTrue(TEXT("손에 들지 않은 장착 무기를 버린다."),
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::DropEquipment, 1)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestNull(TEXT("버린 칸이 빈다."), Inventory->GetEquipment().FindBySlot(1));
	const TArray<APDWorldItemActor*> DroppedRifles = FindGroundItems(World, RifleId);
	TestTrue(TEXT("버린 무기가 장전 탄을 갖고 바닥에 있다."),
		DroppedRifles.ContainsByPredicate([&RifleD](const APDWorldItemActor* Item)
		{
			return Item->GetItemInstance().InstanceId == RifleD.InstanceId && Item->GetItemInstance().LoadedAmmo == 2;
		}));

	// 손에 든 칸을 버리면 손에서 내려놓는다.
	APDWorldItemActor* HeldCAgain = Hand->GetHeldItem();
	TestTrue(TEXT("손에 든 장착 무기를 버린다."),
		Execute(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::DropEquipment, 0)).Status ==
			EPDInventoryCommandStatus::Applied);
	TestNull(TEXT("손이 빈다."), Hand->GetHeldItem());
	TestTrue(TEXT("장착칸이 빈다."), Inventory->GetEquipment().IsEmpty());
	TestTrue(TEXT("든 무기가 그대로 바닥에 놓인다."),
		HeldCAgain && HeldCAgain->GetItemState() == EPDWorldItemState::World &&
			HeldCAgain->GetItemInstance().InstanceId == RifleC.InstanceId);

	// 명령 컴포넌트를 거치면 손을 쓸 수 없을 때 장착칸을 조작하지 않는다.
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	UPDInventoryCommandComponent* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	UAbilitySystemComponent* AbilitySystem = Body->GetAbilitySystemComponent();
	if (TestNotNull(TEXT("명령 컴포넌트가 있다."), Commands) && TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		Controller->PlayerState = Body->GetPlayerState();
		Controller->SetPawn(Body);
		Inventory->ServerAddItem(MakeInstance(RifleId, 1, 1));
		int32 SlotOfNew = INDEX_NONE;
		for (const FPDItemContainerEntry& Entry : Inventory->GetEntries())
		{
			if (Entry.Item.ItemId == RifleId)
			{
				SlotOfNew = Entry.SlotIndex;
			}
		}
		const int32 RevisionBefore = Inventory->GetRevision();
		AbilitySystem->AddLooseGameplayTag(TAG_PD_State_HandsBlocked);
		Commands->SubmitCommand(MakeEquipmentCommand(*Inventory, EPDInventoryCommandType::Equip, SlotOfNew, 0));
		AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_HandsBlocked);
		TestEqual(TEXT("손을 쓸 수 없으면 장착하지 않는다."), Inventory->GetRevision(), RevisionBefore);

		Commands->SelectEquipmentSlot(1);
		TestNull(TEXT("빈 칸 선택은 손을 바꾸지 않는다."), Hand->GetHeldItem());
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Caliber_Rifle, "Test.Caliber.Rifle");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_Caliber_Other, "Test.Caliber.Other");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_AmmoBasic, "Test.Item.AmmoBasic");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_AmmoAdvanced, "Test.Item.AmmoAdvanced");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_AmmoOther, "Test.Item.AmmoOther");

	/** 탄 정의다. 60발 스택, 0.01kg(기획 시험값). */
	UPDItemDefinition* MakeAmmoDefinition(FGameplayTag ItemId, FGameplayTag Caliber, int32 SelectionOrder)
	{
		UPDItemDefinition* Definition = MakeDefinition(ItemId, 60, 0.01f);
		UPDItemAmmoTrait* Ammo = NewObject<UPDItemAmmoTrait>(Definition);
		Ammo->Caliber = Caliber;
		Ammo->SelectionOrder = SelectionOrder;
		Definition->Traits.Add(Ammo);
		return Definition;
	}

	/** 소총 규격 탄을 쓰는 12발 무기다. 처음부터 찬 탄창은 기본탄이다. */
	UPDItemDefinition* MakeCaliberRifle(FGameplayTag StartingAmmo = TAG_Test_AmmoBasic)
	{
		UPDItemDefinition* Rifle = MakeDefinition(TAG_PD_Item_Id_Weapon_AssaultRifle, 1, 1.0f, WeaponMagazineCapacity);
		UPDItemMagazineTrait* Magazine = const_cast<UPDItemMagazineTrait*>(Rifle->FindTrait<UPDItemMagazineTrait>());
		Magazine->Caliber = TAG_Test_Caliber_Rifle;
		Magazine->StartingAmmoItemId = StartingAmmo;
		return Rifle;
	}

	struct FAmmoItemSet
	{
		UPDItemDefinition* Rifle = nullptr;
		UPDItemDefinition* Basic = nullptr;
		UPDItemDefinition* Advanced = nullptr;
		UPDItemDefinition* Other = nullptr;
		UPDItemDefinition* Rare = nullptr;
		UPDItemCatalog* Catalog = nullptr;
	};

	FAmmoItemSet MakeAmmoItemSet()
	{
		FAmmoItemSet Set;
		Set.Rifle = MakeCaliberRifle();
		Set.Basic = MakeAmmoDefinition(TAG_Test_AmmoBasic, TAG_Test_Caliber_Rifle, 0);
		Set.Advanced = MakeAmmoDefinition(TAG_Test_AmmoAdvanced, TAG_Test_Caliber_Rifle, 1);
		Set.Other = MakeAmmoDefinition(TAG_Test_AmmoOther, TAG_Test_Caliber_Other, 0);
		Set.Rare = MakeDefinition(TAG_Test_Rare, 1, 3.0f);
		Set.Catalog = NewObject<UPDItemCatalog>(GetTransientPackage());
		FString Error;
		Set.Catalog->Initialize({ Set.Rifle, Set.Basic, Set.Advanced, Set.Other, Set.Rare }, Error);
		return Set;
	}

	FPDItemInstance MakeLoadedRifle(int32 LoadedAmmo, FGameplayTag LoadedAmmoItemId)
	{
		FPDItemInstance Rifle = FPDItemInstance::MakeNew(TAG_PD_Item_Id_Weapon_AssaultRifle, 1);
		Rifle.LoadedAmmo = LoadedAmmo;
		Rifle.LoadedAmmoItemId = LoadedAmmoItemId;
		return Rifle;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryAmmoCatalogTest,
	"PADO.Inventory.Ammo.Catalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryAmmoCatalogTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	const FAmmoItemSet Items = MakeAmmoItemSet();
	TestTrue(TEXT("탄과 규격 무기로 카탈로그를 만든다."), Items.Catalog->IsInitialized());

	FString Error;
	UPDItemCatalog* WrongStart = NewObject<UPDItemCatalog>(GetTransientPackage());
	TestFalse(TEXT("시작 탄종이 다른 규격이면 카탈로그를 만들지 않는다."),
		WrongStart->Initialize({ MakeCaliberRifle(TAG_Test_AmmoOther), Items.Other }, Error));
	UPDItemCatalog* MissingStart = NewObject<UPDItemCatalog>(GetTransientPackage());
	TestFalse(TEXT("시작 탄종이 목록에 없으면 카탈로그를 만들지 않는다."),
		MissingStart->Initialize({ MakeCaliberRifle() }, Error));
	UPDItemDefinition* NoStart = MakeCaliberRifle(FGameplayTag());
	TestFalse(TEXT("규격이 있는데 시작 탄종이 없으면 정의가 유효하지 않다."), NoStart->Validate(Error));

	TestTrue(TEXT("빈 탄창은 마지막 탄종을 기억할 수 있다."),
		Items.Catalog->ValidateInstance(MakeLoadedRifle(0, TAG_Test_AmmoAdvanced), Error));
	TestTrue(TEXT("한 번도 장전하지 않은 무기는 탄종이 없다."),
		Items.Catalog->ValidateInstance(MakeLoadedRifle(0, FGameplayTag()), Error));
	TestFalse(TEXT("탄이 있으면 탄종도 있어야 한다."),
		Items.Catalog->ValidateInstance(MakeLoadedRifle(5, FGameplayTag()), Error));
	TestFalse(TEXT("다른 규격 탄종은 거부한다."),
		Items.Catalog->ValidateInstance(MakeLoadedRifle(5, TAG_Test_AmmoOther), Error));

	const UPDItemMagazineTrait* Magazine = Items.Rifle->FindTrait<UPDItemMagazineTrait>();
	const TArray<const UPDItemDefinition*> RifleAmmo = Items.Catalog->FindAmmoFor(*Magazine);
	TestTrue(TEXT("같은 규격 탄만 고르는 순서대로 찾는다."),
		RifleAmmo.Num() == 2 && RifleAmmo[0] == Items.Basic && RifleAmmo[1] == Items.Advanced);

	// 들어가는 만큼만 넣는다. 같은 종류 스택부터 채우고 빈 슬롯이 없으면 멈춘다.
	FPDItemContainer Small(2, FPDItemContainer::UnlimitedWeight);
	Small.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_AmmoBasic, 58), *Items.Catalog);
	Small.TryAddAll(FPDItemInstance::MakeNew(TAG_Test_Rare, 1), *Items.Catalog);
	TestEqual(TEXT("스택에 남은 2발만 들어간다."), Small.AddUpTo(TAG_Test_AmmoBasic, 5, *Items.Catalog), 2);
	TestEqual(TEXT("스택이 가득 찬다."), Small.CountByItemId(TAG_Test_AmmoBasic), 60);
	FPDItemContainer Light(4, 0.05f);
	TestEqual(TEXT("무게가 허락하는 만큼만 들어간다."), Light.AddUpTo(TAG_Test_AmmoBasic, 9, *Items.Catalog), 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryAmmoReloadTest,
	"PADO.Inventory.Ammo.Reload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryAmmoReloadTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FAmmoItemSet Items = MakeAmmoItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.Catalog, Inventory) : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();

	// 한 번도 장전하지 않은 무기를 줍는다.
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.Rifle, MakeLoadedRifle(0, FGameplayTag()));
	TestTrue(TEXT("빈 무기를 줍는다."), Body->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr));
	UPDWeaponMagazineComponent* Magazine = Rifle ? Rifle->GetMagazineComponent() : nullptr;
	if (!TestNotNull(TEXT("손의 무기에 탄창이 있다."), Magazine))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	TestFalse(TEXT("인벤토리에 탄이 없으면 재장전하지 않는다."), Magazine->TryStartReload());

	Inventory->ServerAddItem(FPDItemInstance::MakeNew(TAG_Test_AmmoBasic, 20));
	Inventory->ServerAddItem(FPDItemInstance::MakeNew(TAG_Test_AmmoAdvanced, 5));
	Inventory->ServerAddItem(FPDItemInstance::MakeNew(TAG_Test_AmmoOther, 10));
	const TArray<FPDAmmoChoice> Choices = Inventory->GetAmmoChoices(Items.Rifle);
	TestTrue(TEXT("탄종 목록은 맞는 규격의 가진 탄만 순서대로 보여 준다."),
		Choices.Num() == 2 && Choices[0].ItemId == TAG_Test_AmmoBasic && Choices[0].Count == 20 &&
			Choices[1].ItemId == TAG_Test_AmmoAdvanced && Choices[1].Count == 5);

	// 한 번도 장전하지 않은 무기는 기본탄부터 넣는다.
	TestTrue(TEXT("빈 무기를 재장전한다."), Magazine->TryStartReload());
	TestEqual(TEXT("탄창이 찬다."), Magazine->GetCurrentMagazineAmmo(), WeaponMagazineCapacity);
	TestTrue(TEXT("기본탄이 들어간다."), Magazine->GetLoadedAmmoItemId() == TAG_Test_AmmoBasic);
	TestEqual(TEXT("넣은 만큼 인벤토리에서 빠진다."), Inventory->CountByItemId(TAG_Test_AmmoBasic), 8);
	const FPDItemInstance* Equipped = Inventory->GetEquipment().FindBySlot(0);
	TestTrue(TEXT("장착칸에도 탄 수와 탄종이 적힌다."),
		Equipped && Equipped->LoadedAmmo == WeaponMagazineCapacity && Equipped->LoadedAmmoItemId == TAG_Test_AmmoBasic);
	TestFalse(TEXT("가득 찬 탄창은 R로 재장전하지 않는다."), Magazine->TryStartReload());

	// 쏜 만큼 같은 탄종으로 채운다. 모자라면 있는 만큼이다.
	for (int32 Shot = 0; Shot < 10; ++Shot)
	{
		Magazine->TryConsumeRound();
	}
	TestTrue(TEXT("쏜 뒤 재장전한다."), Magazine->TryStartReload());
	TestEqual(TEXT("가진 8발만 넣는다."), Magazine->GetCurrentMagazineAmmo(), 10);
	TestEqual(TEXT("기본탄이 다 떨어진다."), Inventory->CountByItemId(TAG_Test_AmmoBasic), 0);
	TestFalse(TEXT("지금 탄종이 떨어지면 R은 아무것도 하지 않는다."), Magazine->TryStartReload());

	// 탄종 교체는 수동이다. 들어 있던 탄을 돌려받고 고른 탄종을 넣는다.
	TestFalse(TEXT("다른 규격 탄으로는 바꾸지 않는다."), Magazine->TryStartReloadWithAmmo(TAG_Test_AmmoOther));
	TestTrue(TEXT("고급탄으로 바꾼다."), Magazine->TryStartReloadWithAmmo(TAG_Test_AmmoAdvanced));
	TestEqual(TEXT("가진 고급탄 5발만 넣는다."), Magazine->GetCurrentMagazineAmmo(), 5);
	TestTrue(TEXT("탄종이 고급탄이 된다."), Magazine->GetLoadedAmmoItemId() == TAG_Test_AmmoAdvanced);
	TestEqual(TEXT("들어 있던 기본탄 10발을 돌려받는다."), Inventory->CountByItemId(TAG_Test_AmmoBasic), 10);
	TestFalse(TEXT("없는 탄종으로는 바꾸지 않는다."), Magazine->TryStartReloadWithAmmo(TAG_Test_AmmoAdvanced));
	TestFalse(TEXT("고급탄이 떨어지면 R은 기본탄으로 저절로 바꾸지 않는다."), Magazine->TryStartReload());

	// 돌려받을 탄이 넘치면 들어가는 만큼 넣고 나머지만 바닥에 내려놓는다.
	Inventory->ServerAddItem(FPDItemInstance::MakeNew(TAG_Test_AmmoBasic, 10));
	Inventory->ServerAddItem(FPDItemInstance::MakeNew(TAG_Test_AmmoAdvanced, 58));
	for (int32 Guard = 0; Guard < Inventory->GetSlotCapacity() && Inventory->GetContainer().FindFirstEmptySlot() != INDEX_NONE; ++Guard)
	{
		Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	}
	TestEqual(TEXT("빈 슬롯이 없다."), Inventory->GetContainer().FindFirstEmptySlot(), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("기본탄으로 바꾼다."), Magazine->TryStartReloadWithAmmo(TAG_Test_AmmoBasic));
	TestEqual(TEXT("기본탄 12발을 넣는다."), Magazine->GetCurrentMagazineAmmo(), WeaponMagazineCapacity);
	TestEqual(TEXT("남은 기본탄 스택은 그대로 자리를 차지한다."), Inventory->CountByItemId(TAG_Test_AmmoBasic), 8);
	TestEqual(TEXT("돌려받은 고급탄 2발은 스택에 들어간다."), Inventory->CountByItemId(TAG_Test_AmmoAdvanced), 60);
	const TArray<APDWorldItemActor*> Overflow = FindGroundItems(World, TAG_Test_AmmoAdvanced);
	TestTrue(TEXT("들어가지 않은 3발은 바닥에 놓인다."),
		Overflow.Num() == 1 && Overflow[0]->GetItemInstance().Quantity == 3);

	// 무기는 바닥에서도 탄 수와 탄종을 갖고, 다시 주우면 그대로다.
	TestTrue(TEXT("무기를 내려놓는다."), Hand->DropHeldItemUsingSettings(FVector::ZeroVector));
	const FPDItemInstance OnGround = Rifle->GetItemInstance();
	TestTrue(TEXT("바닥의 무기가 탄 수와 탄종을 갖는다."),
		OnGround.LoadedAmmo == WeaponMagazineCapacity && OnGround.LoadedAmmoItemId == TAG_Test_AmmoBasic);
	TestTrue(TEXT("무기를 다시 줍는다."), Body->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr));
	const FPDItemInstance* Again = Inventory->GetEquipment().FindBySlot(0);
	TestTrue(TEXT("장착칸에 탄 수와 탄종이 그대로 들어간다."),
		Again && Again->LoadedAmmo == WeaponMagazineCapacity && Again->LoadedAmmoItemId == TAG_Test_AmmoBasic);

	// 인벤토리가 없는 몸(AI 등)은 예전처럼 시작 탄종으로 가득 채운다.
	ATPSCharacterBase* NoInventory = World->SpawnActor<ATPSCharacterBase>(FVector(0.0f, 500.0f, 0.0f), FRotator::ZeroRotator);
	APDWorldItemActor* AiRifle = SpawnGroundItem(World, Items.Rifle, MakeLoadedRifle(0, FGameplayTag()), FVector(0.0f, 500.0f, 0.0f));
	if (TestNotNull(TEXT("인벤토리가 없는 몸을 만든다."), NoInventory) &&
		TestTrue(TEXT("손 소켓을 구성한다."), PDCharacterTestUtils::ConfigureHolderSocket(NoInventory)) &&
		TestTrue(TEXT("무기를 든다."), NoInventory->GetHeldItemComponent()->TryPickUp(AiRifle)))
	{
		UPDWeaponMagazineComponent* AiMagazine = AiRifle->GetMagazineComponent();
		TestTrue(TEXT("인벤토리 없이 재장전한다."), AiMagazine->TryStartReload());
		TestTrue(TEXT("시작 탄종으로 가득 찬다."),
			AiMagazine->GetCurrentMagazineAmmo() == WeaponMagazineCapacity &&
				AiMagazine->GetLoadedAmmoItemId() == TAG_Test_AmmoBasic);
		TestFalse(TEXT("인벤토리가 없으면 탄종을 바꾸지 않는다."),
			AiMagazine->TryStartReloadWithAmmo(TAG_Test_AmmoAdvanced));
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	/** 퀵슬롯에 등록할 수 있는 소모품 정의다(기획 시험값: 5개 스택, 0.5kg). */
	UPDItemDefinition* MakeQuickslotDefinition(FGameplayTag ItemId)
	{
		UPDItemDefinition* Definition = MakeDefinition(ItemId, 5, 0.5f);
		Definition->Traits.Add(NewObject<UPDItemQuickslotTrait>(Definition));
		return Definition;
	}

	struct FQuickslotItemSet
	{
		FWorldItemSet World;
		UPDItemDefinition* Heal = nullptr;
		UPDItemDefinition* Bandage = nullptr;
	};

	FQuickslotItemSet MakeQuickslotItemSet()
	{
		FQuickslotItemSet Set;
		Set.World = MakeWorldItemSet();
		Set.Heal = MakeQuickslotDefinition(TAG_Test_Heal);
		Set.Bandage = MakeQuickslotDefinition(TAG_Test_Bandage);
		Set.World.Catalog = NewObject<UPDItemCatalog>(GetTransientPackage());
		FString Error;
		Set.World.Catalog->Initialize(
			{ Set.World.Material, Set.World.Rare, Set.World.Rifle, Set.Heal, Set.Bandage },
			Error);
		return Set;
	}

	/** 이 종류가 있는 첫 슬롯이다. 없으면 INDEX_NONE이다. */
	int32 FindSlotOf(const UPDInventoryComponent& Inventory, FGameplayTag ItemId)
	{
		for (const FPDItemContainerEntry& Entry : Inventory.GetContainer().GetEntries())
		{
			if (Entry.Item.ItemId == ItemId)
			{
				return Entry.SlotIndex;
			}
		}
		return INDEX_NONE;
	}

	FPDInventoryCommand MakeRegister(const UPDInventoryComponent& Inventory, FGameplayTag ItemId, int32 Quickslot)
	{
		return MakeCommand(Inventory, EPDInventoryCommandType::RegisterQuickslot, FindSlotOf(Inventory, ItemId), Quickslot);
	}

	FPDInventoryCommand MakeUnregister(int32 Quickslot)
	{
		FPDInventoryCommand Command;
		Command.Type = EPDInventoryCommandType::UnregisterQuickslot;
		Command.TargetSlot = Quickslot;
		return Command;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryQuickslotRegisterTest,
	"PADO.Inventory.Quickslot.Register",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryQuickslotRegisterTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	auto Execute = [Inventory](const FPDInventoryCommand& Command)
	{
		return Inventory->ServerExecuteCommand(Command).Status;
	};

	Inventory->ServerCreateItem(TAG_Test_Heal, 7);
	Inventory->ServerCreateItem(TAG_Test_Bandage, 2);
	Inventory->ServerCreateItem(TAG_Test_Material, 10);
	const int32 UsedSlots = Inventory->GetContainer().GetUsedSlotCount();
	const float Weight = Inventory->GetTotalWeight();

	TestEqual(TEXT("처음에는 등록이 없다."), Inventory->FindQuickslotFor(TAG_Test_Heal), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("등록할 수 없는 아이템은 거절한다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Material, 0)) == EPDInventoryCommandStatus::Rejected);
	TestTrue(TEXT("범위 밖 번호는 거절한다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Heal, 4)) == EPDInventoryCommandStatus::Rejected);

	// 등록은 종류를 가리키기만 한다. 위치·수량·무게는 그대로다.
	TestTrue(TEXT("회복품을 3번에 등록한다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Heal, 0)) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("3번이 회복품을 가리킨다."), Inventory->GetQuickslotItemId(0) == TAG_Test_Heal);
	TestEqual(TEXT("등록해도 슬롯 수는 그대로다."), Inventory->GetContainer().GetUsedSlotCount(), UsedSlots);
	TestEqual(TEXT("등록해도 무게는 그대로다."), Inventory->GetTotalWeight(), Weight, 0.001f);

	// 같은 번호에 같은 종류는 그대로 둔다.
	const int32 RevisionBeforeSame = Inventory->GetRevision();
	TestTrue(TEXT("같은 번호에 같은 종류는 받아들인다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Heal, 0)) == EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("바뀐 것이 없다."), Inventory->GetRevision(), RevisionBeforeSame);

	// 한 종류는 새 번호로 옮기고, 기존 번호는 한 번의 상태 반영으로 비운다.
	const int32 RevisionBeforeMove = Inventory->GetRevision();
	TestTrue(TEXT("회복품을 해제 없이 5번으로 옮긴다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Heal, 2)) == EPDInventoryCommandStatus::Applied);
	TestFalse(TEXT("이전 3번 등록이 풀린다."), Inventory->GetQuickslotItemId(0).IsValid());
	TestTrue(TEXT("새 5번이 회복품을 가리킨다."), Inventory->GetQuickslotItemId(2) == TAG_Test_Heal);
	TestEqual(TEXT("번호 이동은 한 번만 반영한다."), Inventory->GetRevision(), RevisionBeforeMove + 1);
	TestEqual(TEXT("번호 이동 후 슬롯 수는 그대로다."), Inventory->GetContainer().GetUsedSlotCount(), UsedSlots);
	TestEqual(TEXT("번호 이동 후 수량은 그대로다."), Inventory->CountByItemId(TAG_Test_Heal), 7);
	TestEqual(TEXT("번호 이동 후 무게는 그대로다."), Inventory->GetTotalWeight(), Weight, 0.001f);

	// 다른 종류가 있는 번호에 등록하면 바꾼다.
	TestTrue(TEXT("붕대를 3번에 등록한다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Bandage, 0)) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("3번이 붕대다."), Inventory->GetQuickslotItemId(0) == TAG_Test_Bandage);
	TestTrue(TEXT("회복품을 붕대가 있는 3번으로 옮긴다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Heal, 0)) == EPDInventoryCommandStatus::Applied);
	TestFalse(TEXT("이전 5번은 빈 칸이다."), Inventory->GetQuickslotItemId(2).IsValid());
	TestTrue(TEXT("3번은 회복품으로 바뀐다."), Inventory->GetQuickslotItemId(0) == TAG_Test_Heal);
	TestEqual(TEXT("교체된 붕대 등록은 풀린다."), Inventory->FindQuickslotFor(TAG_Test_Bandage), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("회복품을 4번에 등록한다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Heal, 1)) == EPDInventoryCommandStatus::Applied);
	TestFalse(TEXT("연속 이동해도 이전 3번은 빈 칸이다."), Inventory->GetQuickslotItemId(0).IsValid());
	TestEqual(TEXT("가장 최근 번호만 회복품을 가리킨다."), Inventory->FindQuickslotFor(TAG_Test_Heal), 1);
	TestTrue(TEXT("붕대는 3번에 다시 등록할 수 있다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Bandage, 0)) == EPDInventoryCommandStatus::Applied);

	// 나누기는 종류가 그대로라 등록도 그대로다.
	const int32 HealSlot = FindSlotOf(*Inventory, TAG_Test_Heal);
	TestTrue(TEXT("회복품을 나눈다."),
		Execute(MakeCommand(*Inventory, EPDInventoryCommandType::Split, HealSlot, INDEX_NONE, 1)) == EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("나눠도 등록은 그대로다."), Inventory->FindQuickslotFor(TAG_Test_Heal), 1);
	TestEqual(TEXT("합산 수량은 그대로다."), Inventory->CountByItemId(TAG_Test_Heal), 7);

	// 요청을 만든 뒤 내용이 바뀌었으면 받지 않는다.
	FPDInventoryCommand Stale = MakeRegister(*Inventory, TAG_Test_Heal, 3);
	Stale.ExpectedSourceQuantity += 1;
	const int32 RevisionBeforeStale = Inventory->GetRevision();
	TestTrue(TEXT("바뀐 원본은 Stale이다."), Execute(Stale) == EPDInventoryCommandStatus::Stale);
	TestEqual(TEXT("거절한 이동은 기존 등록을 유지한다."), Inventory->FindQuickslotFor(TAG_Test_Heal), 1);
	TestFalse(TEXT("거절한 이동은 새 번호를 채우지 않는다."), Inventory->GetQuickslotItemId(3).IsValid());
	TestEqual(TEXT("거절한 이동은 상태를 반영하지 않는다."), Inventory->GetRevision(), RevisionBeforeStale);

	// 해제는 아이템을 버리거나 쓰지 않는다.
	TestTrue(TEXT("4번 등록을 푼다."), Execute(MakeUnregister(1)) == EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("회복품 등록이 풀렸다."), Inventory->FindQuickslotFor(TAG_Test_Heal), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("해제해도 수량은 그대로다."), Inventory->CountByItemId(TAG_Test_Heal), 7);

	// 보유량이 0이 되면 등록이 풀린다.
	TestTrue(TEXT("회복품을 다시 4번에 등록한다."),
		Execute(MakeRegister(*Inventory, TAG_Test_Heal, 1)) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("회복품을 모두 쓴다."), IsSuccess(Inventory->ServerConsumeByItemId(TAG_Test_Heal, 7)));
	TestFalse(TEXT("다 쓰면 4번이 빈다."), Inventory->GetQuickslotItemId(1).IsValid());
	TestTrue(TEXT("다른 번호는 그대로다."), Inventory->GetQuickslotItemId(0) == TAG_Test_Bandage);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryQuickslotSelectTest,
	"PADO.Inventory.Quickslot.Select",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryQuickslotSelectTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();

	// 무기를 주워 들고 있는 상태에서 시작한다.
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.World.Rifle, MakeInstance(Items.World.Rifle->ItemId, 1, 4));
	TestTrue(TEXT("무기를 줍는다."), Body->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr));
	Inventory->ServerCreateItem(TAG_Test_Heal, 2);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 0));
	const float Weight = Inventory->GetTotalWeight();

	TestFalse(TEXT("빈 칸은 고를 수 없다."), Inventory->ServerSelectQuickslot(2));

	// 3번을 고르면 무기를 넣고 회복품을 손에 든다. 아이템은 인벤토리에 그대로다.
	TestTrue(TEXT("3번을 고른다."), Inventory->ServerSelectQuickslot(0));
	APDWorldItemActor* HealActor = Hand->GetHeldItem();
	TestTrue(TEXT("손에 회복품을 든다."), HealActor && HealActor->GetItemInstance().ItemId == TAG_Test_Heal);
	TestTrue(TEXT("넣은 무기의 액터는 없어진다."), Rifle->IsActorBeingDestroyed());
	TestEqual(TEXT("장착칸 선택이 풀린다."), Inventory->GetSelectedEquipmentSlot(), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("3번을 든다."), Inventory->GetSelectedQuickslot(), 0);
	TestEqual(TEXT("넣은 무기는 장전 탄을 남긴다."), EquippedAmmo(*Inventory, 0), 4);
	TestEqual(TEXT("회복품 수량은 그대로다."), Inventory->CountByItemId(TAG_Test_Heal), 2);
	TestEqual(TEXT("무게도 그대로다."), Inventory->GetTotalWeight(), Weight, 0.001f);
	TestFalse(TEXT("이미 든 칸은 아무것도 하지 않는다."), Inventory->ServerSelectQuickslot(0));

	// 손에 든 종류의 번호를 바꾸어도 손의 액터를 다시 만들거나 사용을 중단하지 않는다.
	TestTrue(TEXT("손에 든 회복품을 5번으로 옮긴다."),
		Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 2)).Status == EPDInventoryCommandStatus::Applied);
	TestFalse(TEXT("손에 들었던 3번 등록이 풀린다."), Inventory->GetQuickslotItemId(0).IsValid());
	TestEqual(TEXT("손의 선택도 새 5번으로 옮긴다."), Inventory->GetSelectedQuickslot(), 2);
	TestTrue(TEXT("번호를 옮겨도 같은 액터를 손에 든다."), HealActor && Hand->GetHeldItem() == HealActor && !HealActor->IsActorBeingDestroyed());
	TestTrue(TEXT("손에 든 회복품을 3번으로 다시 옮긴다."),
		Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 0)).Status == EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("손의 선택은 가장 최근 3번이다."), Inventory->GetSelectedQuickslot(), 0);
	TestFalse(TEXT("중간에 등록했던 5번은 빈 칸이다."), Inventory->GetQuickslotItemId(2).IsValid());
	TestTrue(TEXT("다시 옮겨도 손의 액터는 그대로다."), Hand->GetHeldItem() == HealActor);

	// 버리기 입력에는 반응하지 않는다. 손의 액터는 보여 주기용이라 바닥에 놓으면 아이템이 늘어난다.
	TestFalse(TEXT("손의 회복품은 내려놓지 않는다."), Hand->DropHeldItemUsingSettings(FVector::ZeroVector));
	TestTrue(TEXT("손에 그대로 든다."), Hand->GetHeldItem() == HealActor);
	TestEqual(TEXT("바닥에 회복품이 생기지 않는다."), FindGroundItems(World, TAG_Test_Heal).Num(), 0);

	// 1번을 고르면 무기로 돌아간다.
	TestTrue(TEXT("1번으로 돌아간다."), Inventory->ServerSelectEquipmentSlot(0));
	TestTrue(TEXT("회복품 액터는 없어진다."), HealActor->IsActorBeingDestroyed());
	TestTrue(TEXT("무기를 다시 든다."),
		Hand->GetHeldItem() && Hand->GetHeldItem()->GetItemInstance().ItemId == Items.World.Rifle->ItemId);
	TestEqual(TEXT("퀵슬롯 선택이 풀린다."), Inventory->GetSelectedQuickslot(), static_cast<int32>(INDEX_NONE));

	// 마지막 회복품을 다 쓰면 등록이 풀리고 빈손이 된다.
	TestTrue(TEXT("3번을 다시 고른다."), Inventory->ServerSelectQuickslot(0));
	APDWorldItemActor* LastHeal = Hand->GetHeldItem();
	TestTrue(TEXT("회복품을 모두 쓴다."), IsSuccess(Inventory->ServerConsumeByItemId(TAG_Test_Heal, 2)));
	TestFalse(TEXT("3번 등록이 풀린다."), Inventory->GetQuickslotItemId(0).IsValid());
	TestEqual(TEXT("선택도 풀린다."), Inventory->GetSelectedQuickslot(), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("손의 회복품 액터는 없어진다."), LastHeal && LastHeal->IsActorBeingDestroyed());
	TestNull(TEXT("빈손이 된다."), Hand->GetHeldItem());

	// 죽으면 손의 회복품 액터는 떨어지지 않고 없어진다. 회복품은 시체에 남고 등록은 풀린다(7-2단계).
	Inventory->ServerCreateItem(TAG_Test_Heal, 1);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 1));
	TestTrue(TEXT("4번을 고른다."), Inventory->ServerSelectQuickslot(1));
	APDWorldItemActor* DyingHeal = Hand->GetHeldItem();
	UPDHealthComponent* Health = Body->GetHealthComponent();
	if (TestNotNull(TEXT("체력 컴포넌트가 있다."), Health))
	{
		TestTrue(TEXT("죽는다."), Health->Kill(nullptr, nullptr));
		TestTrue(TEXT("손의 회복품 액터는 없어진다."), DyingHeal && DyingHeal->IsActorBeingDestroyed());
		TestEqual(TEXT("바닥에 회복품이 생기지 않는다."), FindGroundItems(World, TAG_Test_Heal).Num(), 0);
		TestEqual(TEXT("선택이 풀린다."), Inventory->GetSelectedQuickslot(), static_cast<int32>(INDEX_NONE));
		TestFalse(TEXT("등록이 풀린다."), Inventory->GetQuickslotItemId(1).IsValid());
		const UPDCorpseLootComponent* Corpse = Body->GetCorpseLootComponent();
		TestTrue(TEXT("회복품은 시체에 남는다."),
			Corpse && Corpse->GetContainer().CountByItemId(TAG_Test_Heal) == 1 && Inventory->CountByItemId(TAG_Test_Heal) == 0);
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	constexpr float HealDuration = 3.0f;
	constexpr float HealAmount = 40.0f;

	/** 기획 시험값의 회복품 사용 행동이다. 3초, 동료 2m, 체력 40, 완료 시 1개 소모. */
	UPDTimedActionDefinition* MakeHealUseAction(UObject* Outer)
	{
		UPDTimedActionDefinition* UseAction = NewObject<UPDTimedActionDefinition>(Outer);
		UseAction->Duration = HealDuration;
		UseAction->ActionTargeting = NewObject<UPDEventOrSelfTargeting>(UseAction);

		UPDRestoreHealthFragment* Restore = NewObject<UPDRestoreHealthFragment>(UseAction);
		Restore->Amount = HealAmount;
		Restore->bRequired = true;
		FPDActionHookStruct& ExecuteHook = UseAction->ActionHooks.AddDefaulted_GetRef();
		ExecuteHook.HookTag = TAG_PD_ActionHook_OnExecute;
		ExecuteHook.Fragments.Add(Restore);

		FPDActionHookStruct& CompleteHook = UseAction->ActionHooks.AddDefaulted_GetRef();
		CompleteHook.HookTag = TAG_PD_ActionHook_OnComplete;
		CompleteHook.Fragments.Add(NewObject<UPDConsumeInventoryItemFragment>(UseAction));
		return UseAction;
	}

	/** 회복품에 사용 행동을 붙인 퀵슬롯 아이템 묶음이다. */
	FQuickslotItemSet MakeHealItemSet()
	{
		FQuickslotItemSet Set;
		Set.World = MakeWorldItemSet();
		Set.Heal = MakeQuickslotDefinition(TAG_Test_Heal);
		Set.Heal->UseAction = MakeHealUseAction(Set.Heal);
		Set.Bandage = MakeQuickslotDefinition(TAG_Test_Bandage);
		Set.World.Catalog = NewObject<UPDItemCatalog>(GetTransientPackage());
		FString Error;
		Set.World.Catalog->Initialize(
			{ Set.World.Material, Set.World.Rare, Set.World.Rifle, Set.Heal, Set.Bandage },
			Error);
		return Set;
	}

	UPDAbilitySystemComponent* AbilitySystemOf(const ATPSCharacterBase* Body)
	{
		return Body ? Cast<UPDAbilitySystemComponent>(Body->GetAbilitySystemComponent()) : nullptr;
	}

	float HealthOf(const ATPSCharacterBase* Body)
	{
		const UPDAbilitySystemComponent* AbilitySystem = AbilitySystemOf(Body);
		return AbilitySystem
			? AbilitySystem->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute())
			: -1.0f;
	}

	void Damage(ATPSCharacterBase* Body, float Amount)
	{
		if (UPDAbilitySystemComponent* AbilitySystem = AbilitySystemOf(Body))
		{
			UPDGE_Damage::ApplyDamage(*AbilitySystem, *AbilitySystem, Amount, nullptr);
		}
	}

	/** 서 있는 몸이다. 테스트 World는 무브먼트를 틱하지 않으므로 상태를 직접 둔다. */
	void StandStill(ATPSCharacterBase* Body)
	{
		UCharacterMovementComponent* Movement = Body ? Body->GetCharacterMovement() : nullptr;
		if (Movement)
		{
			Movement->SetMovementMode(MOVE_Walking);
			Movement->Velocity = FVector::ZeroVector;
		}
	}

	/** 좌클릭 한 번이다. 누르고 바로 뗀다. 떼도 시간 행동은 이어진다. */
	bool PressUse(UPDHeldItemComponent& Hand)
	{
		const bool bPressed = Hand.PressHeldItemUse();
		Hand.ReleaseHeldItemUse();
		return bPressed;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryQuickslotHealSelfTest,
	"PADO.Inventory.Quickslot.HealSelf",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryQuickslotHealSelfTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeHealItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	UPDAbilitySystemComponent* AbilitySystem = AbilitySystemOf(Body);
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	StandStill(Body);

	Inventory->ServerCreateItem(TAG_Test_Heal, 3);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 0));
	TestTrue(TEXT("3번으로 회복품을 든다."), Inventory->ServerSelectQuickslot(0));

	// 체력이 최대이면 시작하지 않는다.
	PressUse(*Hand);
	TestFalse(TEXT("최대 체력이면 시작하지 않는다."), AbilitySystem->IsTimedActionActive());

	// 3초를 다 채우면 1개를 쓰고 40을 회복한다. 진행 중에 다시 눌러도 새로 시작하지 않는다.
	Damage(Body, 50.0f);
	TestEqual(TEXT("50 피해를 입는다."), HealthOf(Body), 50.0f, 0.01f);
	TestTrue(TEXT("좌클릭으로 시작한다."), PressUse(*Hand));
	TestTrue(TEXT("시간 행동이 진행 중이다."), AbilitySystem->IsTimedActionActive());
	float Remaining = 0.0f;
	float Duration = 0.0f;
	TestTrue(TEXT("진행 상태를 읽는다."), AbilitySystem->GetTimedActionProgress(Remaining, Duration));
	TestEqual(TEXT("진행 시간은 정의의 시간이다."), Duration, HealDuration, 0.01f);
	PDTestWorldUtils::AdvanceTimers(*World, 1.0f);
	PressUse(*Hand);
	TestEqual(TEXT("진행 중에는 회복하지 않는다."), HealthOf(Body), 50.0f, 0.01f);
	TestEqual(TEXT("진행 중에는 소모하지 않는다."), Inventory->CountByItemId(TAG_Test_Heal), 3);
	PDTestWorldUtils::AdvanceTimers(*World, 2.1f);
	TestEqual(TEXT("완료하면 40을 회복한다."), HealthOf(Body), 90.0f, 0.01f);
	TestEqual(TEXT("완료하면 1개를 쓴다."), Inventory->CountByItemId(TAG_Test_Heal), 2);
	TestFalse(TEXT("완료하면 진행 상태가 풀린다."), AbilitySystem->IsTimedActionActive());

	// 움직이면 중단하고 소모하지 않는다. 움직이는 중에는 시작하지 않는다.
	TestTrue(TEXT("다시 시작한다."), PressUse(*Hand));
	Body->GetCharacterMovement()->Velocity = FVector(200.0f, 0.0f, 0.0f);
	PDTestWorldUtils::AdvanceTimers(*World, 0.2f);
	TestFalse(TEXT("움직이면 중단한다."), AbilitySystem->IsTimedActionActive());
	PressUse(*Hand);
	TestFalse(TEXT("움직이는 중에는 시작하지 않는다."), AbilitySystem->IsTimedActionActive());
	StandStill(Body);
	PDTestWorldUtils::AdvanceTimers(*World, 3.1f);
	TestEqual(TEXT("중단하면 회복하지 않는다."), HealthOf(Body), 90.0f, 0.01f);
	TestEqual(TEXT("중단하면 소모하지 않는다."), Inventory->CountByItemId(TAG_Test_Heal), 2);

	// 인벤토리 화면을 열면(서버가 시간 행동을 끝낸다) 중단한다.
	TestTrue(TEXT("다시 시작한다."), PressUse(*Hand));
	TestTrue(TEXT("인벤토리를 열면 시간 행동을 끝낸다."), Body->CancelTimedActions());
	TestFalse(TEXT("진행 상태가 풀린다."), AbilitySystem->IsTimedActionActive());

	// 바닥 물품을 주우면 중단하고 줍는다. 손이 차 있으므로 무기는 장착칸에만 들어간다.
	TestTrue(TEXT("다시 시작한다."), PressUse(*Hand));
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.World.Rifle, MakeInstance(Items.World.Rifle->ItemId, 1, 4));
	TestTrue(TEXT("무기를 줍는다."), Body->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr));
	TestFalse(TEXT("주우면 중단한다."), AbilitySystem->IsTimedActionActive());
	TestTrue(TEXT("손의 회복품은 그대로다."),
		Hand->GetHeldItem() && Hand->GetHeldItem()->GetItemInstance().ItemId == TAG_Test_Heal);

	// 무기로 바꾸면 중단하고 소모하지 않는다.
	TestTrue(TEXT("다시 시작한다."), PressUse(*Hand));
	TestTrue(TEXT("1번으로 무기를 든다."), Inventory->ServerSelectEquipmentSlot(0));
	TestFalse(TEXT("무기로 바꾸면 중단한다."), AbilitySystem->IsTimedActionActive());
	PDTestWorldUtils::AdvanceTimers(*World, 3.1f);
	TestEqual(TEXT("바꿔도 소모하지 않는다."), Inventory->CountByItemId(TAG_Test_Heal), 2);
	TestEqual(TEXT("바꿔도 회복하지 않는다."), HealthOf(Body), 90.0f, 0.01f);
	TestTrue(TEXT("3번으로 회복품을 다시 든다."), Inventory->ServerSelectQuickslot(0));

	// 다른 시간 행동(재장전 등)이 진행 중이면 시작하지 않는다.
	AbilitySystem->AddLooseGameplayTag(TAG_PD_State_TimedAction);
	PressUse(*Hand);
	PDTestWorldUtils::AdvanceTimers(*World, 3.1f);
	TestEqual(TEXT("다른 시간 행동 중에는 회복하지 않는다."), HealthOf(Body), 90.0f, 0.01f);
	AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_TimedAction);

	// 최대 체력을 넘지 않는다.
	TestTrue(TEXT("다시 시작한다."), PressUse(*Hand));
	PDTestWorldUtils::AdvanceTimers(*World, 3.1f);
	TestEqual(TEXT("최대 체력에서 멈춘다."), HealthOf(Body), 100.0f, 0.01f);
	TestEqual(TEXT("1개를 더 쓴다."), Inventory->CountByItemId(TAG_Test_Heal), 1);

	// 마지막 1개를 쓰면 등록이 풀리고 빈손이 된다. 회복은 정상으로 끝난다.
	Damage(Body, 50.0f);
	TestTrue(TEXT("마지막 회복품으로 시작한다."), PressUse(*Hand));
	PDTestWorldUtils::AdvanceTimers(*World, 3.1f);
	TestEqual(TEXT("마지막 회복품도 회복한다."), HealthOf(Body), 90.0f, 0.01f);
	TestEqual(TEXT("모두 썼다."), Inventory->CountByItemId(TAG_Test_Heal), 0);
	TestFalse(TEXT("등록이 풀린다."), Inventory->GetQuickslotItemId(0).IsValid());
	TestNull(TEXT("빈손이 된다."), Hand->GetHeldItem());
	TestFalse(TEXT("진행 상태가 남지 않는다."), AbilitySystem->IsTimedActionActive());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryUseFromBagTest,
	"PADO.Inventory.Use.FromBag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryUseFromBagTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeHealItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	UPDAbilitySystemComponent* AbilitySystem = AbilitySystemOf(Body);
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	StandStill(Body);
	Inventory->ServerCreateItem(TAG_Test_Heal, 2);
	Inventory->ServerCreateItem(TAG_Test_Bandage, 1);

	// 사용 동작이 없는 종류는 가방에서 쓸 수 없다.
	const FPDInventoryCommandResult NoAction = Inventory->ServerExecuteCommand(
		MakeCommand(*Inventory, EPDInventoryCommandType::UseItem, FindSlotOf(*Inventory, TAG_Test_Bandage), INDEX_NONE));
	TestTrue(TEXT("사용 동작이 없으면 거절한다."), NoAction.Status == EPDInventoryCommandStatus::Rejected);

	// 화면이 본 수량과 다르면 다른 아이템을 쓰지 않는다.
	FPDInventoryCommand Use = MakeCommand(*Inventory, EPDInventoryCommandType::UseItem, FindSlotOf(*Inventory, TAG_Test_Heal), INDEX_NONE);
	FPDInventoryCommand Old = Use;
	Old.ExpectedSourceQuantity += 1;
	TestTrue(TEXT("바뀐 내용이면 Stale이다."), Inventory->ServerExecuteCommand(Old).Status == EPDInventoryCommandStatus::Stale);

	// 최대 체력이면 회복 동작이 시작되지 않는다. 인벤토리도 그대로다.
	TestTrue(TEXT("최대 체력이면 시작하지 않는다."), Inventory->ServerExecuteCommand(Use).Status != EPDInventoryCommandStatus::Applied);
	TestFalse(TEXT("시간 행동이 생기지 않는다."), AbilitySystem->IsTimedActionActive());
	TestEqual(TEXT("최대 체력이면 소모하지 않는다."), Inventory->CountByItemId(TAG_Test_Heal), 2);

	Damage(Body, 50.0f);
	const FPDInventoryCommandResult Started = Inventory->ServerExecuteCommand(Use);
	if (!TestTrue(TEXT("가방에서 사용을 시작한다."), Started.Status == EPDInventoryCommandStatus::Applied))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	TestTrue(TEXT("가방에서 쓰면 손에 들지 않고 시간 행동이 시작된다."), AbilitySystem->IsTimedActionActive());
	TestNull(TEXT("손에 들지 않는다."), Body->GetHeldItemComponent()->GetHeldItem());
	TestTrue(TEXT("진행 중에는 다시 시작하지 않는다."), Inventory->ServerExecuteCommand(Use).Status != EPDInventoryCommandStatus::Applied);
	PDTestWorldUtils::AdvanceTimers(*World, 1.0f);
	TestEqual(TEXT("끝나기 전에는 회복하지 않는다."), HealthOf(Body), 50.0f, 0.01f);
	TestEqual(TEXT("끝나기 전에는 수량이 그대로다."), Inventory->CountByItemId(TAG_Test_Heal), 2);
	PDTestWorldUtils::AdvanceTimers(*World, HealDuration - 1.0f + 0.1f);
	TestEqual(TEXT("완료하면 40을 회복한다."), HealthOf(Body), 90.0f, 0.01f);
	TestEqual(TEXT("완료하면 1개를 쓴다."), Inventory->CountByItemId(TAG_Test_Heal), 1);
	TestFalse(TEXT("완료하면 진행 상태가 풀린다."), AbilitySystem->IsTimedActionActive());
	TestNull(TEXT("완료해도 빈손이다."), Body->GetHeldItemComponent()->GetHeldItem());

	// 가방 사용을 중단하면 회복과 소모가 모두 없다.
	Use = MakeCommand(*Inventory, EPDInventoryCommandType::UseItem, FindSlotOf(*Inventory, TAG_Test_Heal), INDEX_NONE);
	TestTrue(TEXT("남은 회복품으로 다시 시작한다."), Inventory->ServerExecuteCommand(Use).Status == EPDInventoryCommandStatus::Applied);
	PDTestWorldUtils::AdvanceTimers(*World, 1.0f);
	TestTrue(TEXT("가방 사용을 중단한다."), Body->CancelTimedActions());
	PDTestWorldUtils::AdvanceTimers(*World, HealDuration + 0.1f);
	TestEqual(TEXT("중단하면 회복하지 않는다."), HealthOf(Body), 90.0f, 0.01f);
	TestEqual(TEXT("중단하면 소모하지 않는다."), Inventory->CountByItemId(TAG_Test_Heal), 1);
	TestFalse(TEXT("중단하면 진행 상태가 풀린다."), AbilitySystem->IsTimedActionActive());

	// 다른 물건을 든 상태에서도 가방에서 고른 종류만 쓴다. 마지막 1개를 써도 무기는 유지한다.
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.World.Rifle, MakeInstance(Items.World.Rifle->ItemId, 1, 4));
	if (!TestTrue(TEXT("무기를 든다."), Body->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr)))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	APDWorldItemActor* HeldWeapon = Body->GetHeldItemComponent()->GetHeldItem();
	if (!TestNotNull(TEXT("손에 무기가 있다."), HeldWeapon))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Damage(Body, 50.0f);
	Use = MakeCommand(*Inventory, EPDInventoryCommandType::UseItem, FindSlotOf(*Inventory, TAG_Test_Heal), INDEX_NONE);
	TestTrue(TEXT("무기를 든 채 마지막 회복품을 사용한다."), Inventory->ServerExecuteCommand(Use).Status == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("사용 중 무기를 유지한다."), Body->GetHeldItemComponent()->GetHeldItem() == HeldWeapon);
	PDTestWorldUtils::AdvanceTimers(*World, HealDuration + 0.1f);
	TestEqual(TEXT("마지막 회복품도 회복한다."), HealthOf(Body), 80.0f, 0.01f);
	TestEqual(TEXT("마지막 1개를 소모한다."), Inventory->CountByItemId(TAG_Test_Heal), 0);
	TestEqual(TEXT("다른 종류는 소모하지 않는다."), Inventory->CountByItemId(TAG_Test_Bandage), 1);
	TestTrue(TEXT("완료해도 손의 무기는 유지한다."), Body->GetHeldItemComponent()->GetHeldItem() == HeldWeapon);
	TestFalse(TEXT("마지막 사용 후 진행 상태가 남지 않는다."), AbilitySystem->IsTimedActionActive());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryQuickslotHealTeammateTest,
	"PADO.Inventory.Quickslot.HealTeammate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryQuickslotHealTeammateTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeHealItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Healer = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	ATPSCharacterBase* Patient = World
		? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(150.0f, 0.0f, 0.0f))
		: nullptr;
	UPDAbilitySystemComponent* AbilitySystem = AbilitySystemOf(Healer);
	if (!TestNotNull(TEXT("회복하는 몸을 만든다."), Healer) ||
		!TestNotNull(TEXT("회복받는 동료를 만든다."), Patient) ||
		!TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDHeldItemComponent* Hand = Healer->GetHeldItemComponent();
	StandStill(Healer);
	Healer->SetActorLocation(FVector::ZeroVector);
	Patient->SetActorLocation(FVector(150.0f, 0.0f, 0.0f));

	Inventory->ServerCreateItem(TAG_Test_Heal, 3);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 0));
	TestTrue(TEXT("3번으로 회복품을 든다."), Inventory->ServerSelectQuickslot(0));

	TestTrue(TEXT("살아 있는 다른 플레이어는 동료다."), Hand->IsUsableTeammate(Patient));
	TestFalse(TEXT("자신은 동료가 아니다."), Hand->IsUsableTeammate(Healer));

	// 동료가 최대 체력이면 시작하지 않는다.
	Hand->UseHeldItemWithTarget(Patient);
	TestFalse(TEXT("최대 체력인 동료에게는 시작하지 않는다."), AbilitySystem->IsTimedActionActive());

	// 거리 밖이면 시작하지 않는다.
	Damage(Patient, 50.0f);
	Patient->SetActorLocation(FVector(300.0f, 0.0f, 0.0f));
	Hand->UseHeldItemWithTarget(Patient);
	TestFalse(TEXT("2m 밖의 동료에게는 시작하지 않는다."), AbilitySystem->IsTimedActionActive());

	// 2m 안이면 3초 뒤 동료가 40을 회복하고 내 회복품을 1개 쓴다.
	Patient->SetActorLocation(FVector(150.0f, 0.0f, 0.0f));
	TestTrue(TEXT("동료에게 시작한다."), Hand->UseHeldItemWithTarget(Patient));
	TestTrue(TEXT("시간 행동이 진행 중이다."), AbilitySystem->IsTimedActionActive());
	float RecipientRemaining = 0.f, RecipientDuration = 0.f, SourceRemaining = 0.f, SourceDuration = 0.f;
	bool bReceivingHealing = false;
	auto* PatientASC = AbilitySystemOf(Patient);
	TestTrue(TEXT("Recipient observes the real healing ability"), PatientASC->GetReceivedTimedActionProgress(RecipientRemaining, RecipientDuration, bReceivingHealing));
	TestTrue(TEXT("Recipient action is identified as healing"), bReceivingHealing);
	TestFalse(TEXT("Receiving treatment does not block the patient's own actions"), PatientASC->IsTimedActionActive());
	AbilitySystem->GetTimedActionProgress(SourceRemaining, SourceDuration);
	TestEqual(TEXT("Both sides share the effective duration"), RecipientDuration, SourceDuration, .001f);
	TestEqual(TEXT("Both sides share the same initial remaining time"), RecipientRemaining, SourceRemaining, .01f);
	PDTestWorldUtils::AdvanceTimers(*World, HealDuration + 0.1f);
	TestFalse(TEXT("Completion removes recipient progress"), PatientASC->GetReceivedTimedActionProgress(RecipientRemaining, RecipientDuration, bReceivingHealing));
	TestEqual(TEXT("동료가 40을 회복한다."), HealthOf(Patient), 90.0f, 0.01f);
	TestEqual(TEXT("내 체력은 그대로다."), HealthOf(Healer), 100.0f, 0.01f);
	TestEqual(TEXT("내 회복품을 1개 쓴다."), Inventory->CountByItemId(TAG_Test_Heal), 2);

	// 진행 중 동료가 2m 밖으로 나가면 중단하고 소모하지 않는다.
	TestTrue(TEXT("다시 시작한다."), Hand->UseHeldItemWithTarget(Patient));
	Patient->SetActorLocation(FVector(300.0f, 0.0f, 0.0f));
	PDTestWorldUtils::AdvanceTimers(*World, 0.2f);
	TestFalse(TEXT("동료가 벗어나면 중단한다."), AbilitySystem->IsTimedActionActive());
	TestFalse(TEXT("Cancellation removes recipient progress"), PatientASC->GetReceivedTimedActionProgress(RecipientRemaining, RecipientDuration, bReceivingHealing));
	PDTestWorldUtils::AdvanceTimers(*World, HealDuration);
	TestEqual(TEXT("벗어나면 회복하지 않는다."), HealthOf(Patient), 90.0f, 0.01f);
	TestEqual(TEXT("벗어나면 소모하지 않는다."), Inventory->CountByItemId(TAG_Test_Heal), 2);

	// 진행 중 동료가 쓰러지면 중단한다. 쓰러진 동료는 대상이 아니다.
	Patient->SetActorLocation(FVector(150.0f, 0.0f, 0.0f));
	Damage(Patient, 50.0f);
	TestTrue(TEXT("다시 시작한다."), Hand->UseHeldItemWithTarget(Patient));
	Damage(Patient, 40.0f);
	TestFalse(TEXT("동료가 쓰러진다."), Patient->IsAlive());
	PDTestWorldUtils::AdvanceTimers(*World, 0.2f);
	TestFalse(TEXT("동료가 쓰러지면 중단한다."), AbilitySystem->IsTimedActionActive());
	TestFalse(TEXT("Patient downing removes recipient progress"), PatientASC->GetReceivedTimedActionProgress(RecipientRemaining, RecipientDuration, bReceivingHealing));
	TestEqual(TEXT("쓰러지면 소모하지 않는다."), Inventory->CountByItemId(TAG_Test_Heal), 2);
	TestFalse(TEXT("쓰러진 동료는 대상이 아니다."), Hand->IsUsableTeammate(Patient));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryTimedActionReloadBlockedTest,
	"PADO.Inventory.TimedAction.ReloadBlocked",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryTimedActionReloadBlockedTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FWorldItemSet Items = MakeWorldItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.Catalog, Inventory) : nullptr;
	UPDAbilitySystemComponent* AbilitySystem = AbilitySystemOf(Body);
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	// 탄이 덜 찬 무기를 든다. 규격이 없는 시험 탄창은 재장전하면 가득 찬다.
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.Rifle, MakeInstance(Items.Rifle->ItemId, 1, 4));
	TestTrue(TEXT("무기를 줍는다."), Body->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr));
	UPDWeaponMagazineComponent* Magazine = Rifle->GetMagazineComponent();
	if (!TestNotNull(TEXT("탄창이 있다."), Magazine))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	// 회복품 사용 같은 다른 시간 행동이 진행 중이면 재장전을 시작하지 않는다.
	AbilitySystem->AddLooseGameplayTag(TAG_PD_State_TimedAction);
	TestFalse(TEXT("다른 시간 행동 중에는 재장전하지 않는다."), Magazine->TryStartReload());
	TestEqual(TEXT("탄은 그대로다."), Magazine->GetCurrentMagazineAmmo(), 4);
	AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_TimedAction);
	TestTrue(TEXT("끝나면 재장전한다."), Magazine->TryStartReload());
	TestEqual(TEXT("가득 채운다."), Magazine->GetCurrentMagazineAmmo(), WeaponMagazineCapacity);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	/** 월드 시각과 타이머를 함께 진행한다. 정체 확인은 서버 시각으로 끝을 잰다. */
	void AdvanceWorldTime(UWorld& World, float Seconds)
	{
		World.TimeSeconds += Seconds;
		PDTestWorldUtils::AdvanceTimers(World, Seconds);
	}

	APDLootBoxActor* SpawnLootBox(UWorld* World, UPDItemCatalog* Catalog, const FVector& Location = FVector(100.0f, 0.0f, 0.0f))
	{
		APDLootBoxActor* Box = World ? World->SpawnActor<APDLootBoxActor>(Location, FRotator::ZeroRotator) : nullptr;
		if (Box && Box->GetLootContainer())
		{
			Box->GetLootContainer()->SetCatalogOverride(Catalog);
		}
		return Box;
	}

	/** 이 컨테이너 칸의 아이템으로 요청을 만든다. */
	FPDInventoryCommand MakeTake(const UPDLootContainerComponent& Loot, int32 ContainerSlot, int32 TargetSlot = INDEX_NONE)
	{
		FPDInventoryCommand Command;
		Command.Type = EPDInventoryCommandType::TakeFromContainer;
		Command.SourceSlot = ContainerSlot;
		Command.TargetSlot = TargetSlot;
		if (const FPDItemInstance* Source = Loot.GetContainer().FindBySlot(ContainerSlot))
		{
			Command.ExpectedSourceId = Source->InstanceId;
			Command.ExpectedSourceQuantity = Source->Quantity;
		}
		return Command;
	}

	/** 이 컨테이너에서 이 종류가 있는 첫 칸이다. */
	int32 FindLootSlotOf(const UPDLootContainerComponent& Loot, FGameplayTag ItemId)
	{
		for (const FPDItemContainerEntry& Entry : Loot.GetContainer().GetEntries())
		{
			if (Entry.Item.ItemId == ItemId)
			{
				return Entry.SlotIndex;
			}
		}
		return INDEX_NONE;
	}

	/** 이 플레이어가 컨테이너의 모든 아이템 정체를 확인할 때까지 연다. */
	void RevealAll(UWorld& World, UPDLootContainerComponent& Loot, APlayerState* Viewer)
	{
		Loot.ServerBeginViewing(Viewer);
		for (int32 Step = 0; Step < Loot.GetContainer().GetUsedSlotCount() + 1; ++Step)
		{
			AdvanceWorldTime(World, Loot.GetRevealSecondsPerItem() + 0.05f);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryLootTableTest,
	"PADO.Inventory.Loot.Table",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryLootTableTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	const FWorldItemSet Items = MakeWorldItemSet();

	// 세트: 모든 후보가 한 번씩 나온다. 스택을 넘는 수량은 나뉘고, 빈 종류는 아무것도 내지 않는다.
	UPDLootTable* SetTable = NewObject<UPDLootTable>(GetTransientPackage());
	FPDLootRoll& SetRoll = SetTable->Rolls.AddDefaulted_GetRef();
	SetRoll.MaxPicks = 0;
	FPDLootEntry& Material = SetRoll.Pool.AddDefaulted_GetRef();
	Material.ItemId = TAG_Test_Material;
	Material.MinCount = 25;
	Material.MaxCount = 25;
	FPDLootEntry& Rare = SetRoll.Pool.AddDefaulted_GetRef();
	Rare.ItemId = TAG_Test_Rare;
	Rare.MinCount = 2;
	Rare.MaxCount = 2;
	SetRoll.Pool.AddDefaulted();

	FRandomStream Random(7);
	TArray<FPDItemInstance> Rolled;
	SetTable->Roll(*Items.Catalog, Random, Rolled);
	int32 MaterialCount = 0;
	int32 MaterialStacks = 0;
	int32 RareStacks = 0;
	for (const FPDItemInstance& Item : Rolled)
	{
		if (Item.ItemId == TAG_Test_Material)
		{
			MaterialCount += Item.Quantity;
			++MaterialStacks;
			TestTrue(TEXT("한 스택은 최대 스택을 넘지 않는다."), Item.Quantity <= 20);
		}
		else if (Item.ItemId == TAG_Test_Rare)
		{
			++RareStacks;
		}
	}
	TestEqual(TEXT("세트는 일반 재료 25개를 낸다."), MaterialCount, 25);
	TestEqual(TEXT("20개 스택이라 둘로 나뉜다."), MaterialStacks, 2);
	TestEqual(TEXT("쌓지 않는 희귀 재료는 하나씩이다."), RareStacks, 2);
	TestEqual(TEXT("빈 종류는 아무것도 내지 않는다."), Rolled.Num(), 4);

	// 가중 추출: 정해진 횟수 범위만큼 뽑고, 하위 테이블이 뽑히면 그 결과를 넣는다.
	UPDLootTable* PickTable = NewObject<UPDLootTable>(GetTransientPackage());
	FPDLootRoll& PickRoll = PickTable->Rolls.AddDefaulted_GetRef();
	PickRoll.MinPicks = 3;
	PickRoll.MaxPicks = 3;
	FPDLootEntry& SubEntry = PickRoll.Pool.AddDefaulted_GetRef();
	SubEntry.SubTable = SetTable;
	SubEntry.Weight = 1;
	Rolled.Reset();
	PickTable->Roll(*Items.Catalog, Random, Rolled);
	TestEqual(TEXT("하위 테이블을 세 번 굴린다."), Rolled.Num(), 12);

	// 같은 씨앗이면 같은 결과다.
	UPDLootTable* WeightedTable = NewObject<UPDLootTable>(GetTransientPackage());
	FPDLootRoll& WeightedRoll = WeightedTable->Rolls.AddDefaulted_GetRef();
	WeightedRoll.MinPicks = 1;
	WeightedRoll.MaxPicks = 4;
	FPDLootEntry& Heavy = WeightedRoll.Pool.AddDefaulted_GetRef();
	Heavy.ItemId = TAG_Test_Material;
	Heavy.Weight = 9;
	FPDLootEntry& Light = WeightedRoll.Pool.AddDefaulted_GetRef();
	Light.ItemId = TAG_Test_Rare;
	Light.Weight = 1;
	FRandomStream First(1234);
	FRandomStream Second(1234);
	TArray<FPDItemInstance> FirstRolled;
	TArray<FPDItemInstance> SecondRolled;
	WeightedTable->Roll(*Items.Catalog, First, FirstRolled);
	WeightedTable->Roll(*Items.Catalog, Second, SecondRolled);
	TestTrue(TEXT("뽑는 횟수는 범위 안이다."), FirstRolled.Num() >= 1 && FirstRolled.Num() <= 4);
	TestEqual(TEXT("같은 씨앗이면 같은 개수다."), FirstRolled.Num(), SecondRolled.Num());
	for (int32 Index = 0; Index < FMath::Min(FirstRolled.Num(), SecondRolled.Num()); ++Index)
	{
		TestTrue(TEXT("같은 씨앗이면 같은 종류다."), FirstRolled[Index].ItemId == SecondRolled[Index].ItemId);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryLootRevealTest,
	"PADO.Inventory.Loot.Reveal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryLootRevealTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FWorldItemSet Items = MakeWorldItemSet();
	APDLootBoxActor* Box = SpawnLootBox(World, Items.Catalog);
	ATPSCharacterBase* First = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World) : nullptr;
	ATPSCharacterBase* Second = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0.0f, 200.0f, 0.0f)) : nullptr;
	UPDLootContainerComponent* Loot = Box ? Box->GetLootContainer() : nullptr;
	APlayerState* FirstViewer = First ? First->GetPlayerState() : nullptr;
	APlayerState* SecondViewer = Second ? Second->GetPlayerState() : nullptr;
	if (!TestNotNull(TEXT("상자를 만든다."), Loot) ||
		!TestNotNull(TEXT("첫 플레이어가 있다."), FirstViewer) ||
		!TestNotNull(TEXT("둘째 플레이어가 있다."), SecondViewer))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	// 칸 0, 1, 2에 아이템을 넣는다.
	Loot->ServerCreateItem(TAG_Test_Material, 5);
	Loot->ServerCreateItem(TAG_Test_Rare, 1);
	Loot->ServerCreateItem(Items.Rifle->ItemId, 1);
	const FGuid MaterialId = Loot->GetContainer().FindBySlot(0)->InstanceId;
	const FGuid RareId = Loot->GetContainer().FindBySlot(1)->InstanceId;
	const FGuid AmmoId = Loot->GetContainer().FindBySlot(2)->InstanceId;
	TestFalse(TEXT("열기 전에는 아무것도 모른다."), Loot->IsRevealedFor(FirstViewer, MaterialId));

	// 열면 첫 칸부터 하나씩 확인한다.
	Loot->ServerBeginViewing(FirstViewer);
	FGuid Revealing;
	float Remaining = 0.0f;
	TestTrue(TEXT("열면 확인을 시작한다."), Loot->GetRevealProgress(FirstViewer, Revealing, Remaining));
	TestTrue(TEXT("첫 칸부터 확인한다."), Revealing == MaterialId);
	TestEqual(TEXT("하나에 1초다."), Remaining, 1.0f, 0.01f);
	AdvanceWorldTime(*World, 0.5f);
	TestFalse(TEXT("1초 전에는 드러나지 않는다."), Loot->IsRevealedFor(FirstViewer, MaterialId));
	AdvanceWorldTime(*World, 0.55f);
	TestTrue(TEXT("1초 뒤 첫 아이템이 드러난다."), Loot->IsRevealedFor(FirstViewer, MaterialId));
	Loot->GetRevealProgress(FirstViewer, Revealing, Remaining);
	TestTrue(TEXT("다음 칸으로 넘어간다."), Revealing == RareId);

	// 닫으면 멈추고, 다시 열면 이어서 한다. 드러난 아이템은 그대로다.
	Loot->ServerEndViewing(FirstViewer);
	TestFalse(TEXT("닫으면 확인이 멈춘다."), Loot->GetRevealProgress(FirstViewer, Revealing, Remaining));
	AdvanceWorldTime(*World, 3.0f);
	TestFalse(TEXT("닫아 둔 동안은 드러나지 않는다."), Loot->IsRevealedFor(FirstViewer, RareId));
	Loot->ServerBeginViewing(FirstViewer);
	Loot->GetRevealProgress(FirstViewer, Revealing, Remaining);
	TestTrue(TEXT("다시 열면 이어서 확인한다."), Revealing == RareId);
	TestTrue(TEXT("드러난 아이템은 그대로다."), Loot->IsRevealedFor(FirstViewer, MaterialId));

	// 확인 상태는 플레이어마다 따로다.
	Loot->ServerBeginViewing(SecondViewer);
	Loot->GetRevealProgress(SecondViewer, Revealing, Remaining);
	TestTrue(TEXT("다른 플레이어는 첫 칸부터 확인한다."), Revealing == MaterialId);
	TestFalse(TEXT("다른 플레이어는 아직 모른다."), Loot->IsRevealedFor(SecondViewer, MaterialId));

	AdvanceWorldTime(*World, 1.05f);
	AdvanceWorldTime(*World, 1.05f);
	TestTrue(TEXT("첫 플레이어는 셋 다 안다."), Loot->IsRevealedFor(FirstViewer, AmmoId));
	TestFalse(TEXT("첫 플레이어는 더 확인할 것이 없다."), Loot->GetRevealProgress(FirstViewer, Revealing, Remaining));
	TestTrue(TEXT("둘째 플레이어는 두 개까지 안다."), Loot->IsRevealedFor(SecondViewer, RareId));
	TestFalse(TEXT("둘째 플레이어는 셋째를 아직 모른다."), Loot->IsRevealedFor(SecondViewer, AmmoId));

	// 새로 들어온 아이템은 연 플레이어가 이어서 확인한다. 넣은 사람은 바로 안다.
	// 쌓이지 않는 종류라 새 칸(3)에 들어간다.
	Loot->ServerCreateItem(TAG_Test_Rare, 1);
	Loot->ServerRevealItemKindFor(FirstViewer, TAG_Test_Rare);
	const FPDItemInstance* NewRare = Loot->GetContainer().FindBySlot(3);
	if (TestNotNull(TEXT("새 칸에 들어간다."), NewRare))
	{
		TestTrue(TEXT("넣은 종류는 넣은 사람이 안다."), Loot->IsRevealedFor(FirstViewer, NewRare->InstanceId));
		TestFalse(TEXT("다른 사람은 확인해야 한다."), Loot->IsRevealedFor(SecondViewer, NewRare->InstanceId));
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryLootTransferTest,
	"PADO.Inventory.Loot.Transfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryLootTransferTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	APDLootBoxActor* Box = World ? SpawnLootBox(World, Items.World.Catalog) : nullptr;
	UPDLootContainerComponent* Loot = Box ? Box->GetLootContainer() : nullptr;
	APlayerState* Viewer = Body ? Body->GetPlayerState() : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("상자를 만든다."), Loot) ||
		!TestNotNull(TEXT("플레이어가 있다."), Viewer))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	auto Execute = [Inventory, Loot](const FPDInventoryCommand& Command)
	{
		return Inventory->ServerExecuteContainerCommand(Command, *Loot).Status;
	};

	Loot->ServerCreateItem(TAG_Test_Material, 15);
	Loot->ServerCreateItem(TAG_Test_Rare, 1);
	Loot->ServerCreateItem(Items.World.Rifle->ItemId, 1);

	// 정체를 모르는 아이템은 가져올 수 없다.
	TestTrue(TEXT("확인 전에는 가져올 수 없다."),
		Execute(MakeTake(*Loot, FindLootSlotOf(*Loot, TAG_Test_Material))) == EPDInventoryCommandStatus::NotAllowed);
	RevealAll(*World, *Loot, Viewer);
	TestTrue(TEXT("모두 확인했다."), Loot->IsRevealedFor(Viewer, Loot->GetContainer().FindBySlot(2)->InstanceId));

	// 빈 슬롯에 놓으면 그 자리로 가져온다. ID는 그대로다.
	const FGuid MaterialId = Loot->GetContainer().FindBySlot(FindLootSlotOf(*Loot, TAG_Test_Material))->InstanceId;
	TestTrue(TEXT("일반 재료를 3번 슬롯으로 가져온다."),
		Execute(MakeTake(*Loot, FindLootSlotOf(*Loot, TAG_Test_Material), 3)) == EPDInventoryCommandStatus::Applied);
	const FPDItemInstance* Taken = Inventory->GetContainer().FindBySlot(3);
	TestTrue(TEXT("3번 슬롯에 같은 ID로 들어온다."), Taken && Taken->InstanceId == MaterialId && Taken->Quantity == 15);
	TestEqual(TEXT("상자에서 빠진다."), FindLootSlotOf(*Loot, TAG_Test_Material), static_cast<int32>(INDEX_NONE));

	// 요청을 만든 뒤 바뀌었으면 Stale이다(다른 사람이 먼저 가져간 경우).
	FPDInventoryCommand Stale = MakeTake(*Loot, FindLootSlotOf(*Loot, TAG_Test_Rare));
	Stale.ExpectedSourceQuantity += 1;
	TestTrue(TEXT("바뀐 원본은 Stale이다."), Execute(Stale) == EPDInventoryCommandStatus::Stale);

	// 넣으면 같은 종류부터 채우고, 넣은 종류는 넣은 사람이 안다.
	FPDInventoryCommand Put;
	Put.Type = EPDInventoryCommandType::PutIntoContainer;
	Put.SourceSlot = 3;
	Put.ExpectedSourceId = MaterialId;
	Put.ExpectedSourceQuantity = 15;
	TestTrue(TEXT("일반 재료를 상자에 넣는다."), Execute(Put) == EPDInventoryCommandStatus::Applied);
	TestNull(TEXT("인벤토리에서 빠진다."), Inventory->GetContainer().FindBySlot(3));
	const int32 PutSlot = FindLootSlotOf(*Loot, TAG_Test_Material);
	TestTrue(TEXT("상자에 들어간다."), PutSlot != INDEX_NONE);
	TestTrue(TEXT("넣은 사람은 정체를 안다."),
		PutSlot != INDEX_NONE && Loot->IsRevealedFor(Viewer, Loot->GetContainer().FindBySlot(PutSlot)->InstanceId));

	// 묶음 전체를 담지 못하면 거절하고 둘 다 그대로다.
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	const int32 UsedSlots = Inventory->GetContainer().GetUsedSlotCount();
	const int32 LootUsedSlots = Loot->GetContainer().GetUsedSlotCount();
	TestTrue(TEXT("무게를 넘으면 가져오지 않는다."),
		Execute(MakeTake(*Loot, FindLootSlotOf(*Loot, TAG_Test_Rare))) == EPDInventoryCommandStatus::Rejected);
	TestEqual(TEXT("인벤토리는 그대로다."), Inventory->GetContainer().GetUsedSlotCount(), UsedSlots);
	TestEqual(TEXT("상자도 그대로다."), Loot->GetContainer().GetUsedSlotCount(), LootUsedSlots);

	// 상자의 무기는 빈 장착칸에 넣고, 손이 비어 있으면 바로 든다.
	FPDInventoryCommand TakeWeapon = MakeTake(*Loot, FindLootSlotOf(*Loot, Items.World.Rifle->ItemId));
	TakeWeapon.Type = EPDInventoryCommandType::TakeFromContainerToEquipment;
	const FGuid RifleId = TakeWeapon.ExpectedSourceId;
	TestTrue(TEXT("무기를 장착칸으로 가져온다."), Execute(TakeWeapon) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("첫 장착칸에 들어간다."),
		Inventory->GetEquipment().FindBySlot(0) && Inventory->GetEquipment().FindBySlot(0)->InstanceId == RifleId);
	TestTrue(TEXT("빈손이었으니 바로 든다."),
		Hand->GetHeldItem() && Hand->GetHeldItem()->GetItemInstance().InstanceId == RifleId);

	// 손에 든 무기를 상자에 넣으면 손에서 넣는다. 장전 탄은 그대로다.
	if (UPDWeaponMagazineComponent* Magazine = Hand->GetHeldItem() ? Hand->GetHeldItem()->GetMagazineComponent() : nullptr)
	{
		Magazine->InitializeMagazineWithAmmo(5, FGameplayTag());
	}
	APDWorldItemActor* HeldRifle = Hand->GetHeldItem();
	FPDInventoryCommand PutWeapon;
	PutWeapon.Type = EPDInventoryCommandType::PutEquipmentIntoContainer;
	PutWeapon.SourceSlot = 0;
	PutWeapon.ExpectedSourceId = RifleId;
	PutWeapon.ExpectedSourceQuantity = 1;
	TestTrue(TEXT("손에 든 무기를 상자에 넣는다."), Execute(PutWeapon) == EPDInventoryCommandStatus::Applied);
	TestNull(TEXT("장착칸이 빈다."), Inventory->GetEquipment().FindBySlot(0));
	TestTrue(TEXT("손의 무기 액터는 없어진다."), HeldRifle && HeldRifle->IsActorBeingDestroyed());
	TestEqual(TEXT("선택이 풀린다."), Inventory->GetSelectedEquipmentSlot(), static_cast<int32>(INDEX_NONE));
	const int32 RifleSlot = FindLootSlotOf(*Loot, Items.World.Rifle->ItemId);
	const FPDItemInstance* StoredRifle = RifleSlot != INDEX_NONE ? Loot->GetContainer().FindBySlot(RifleSlot) : nullptr;
	TestTrue(TEXT("상자의 무기는 장전 탄 5발을 갖는다."), StoredRifle && StoredRifle->LoadedAmmo == 5);

	// 퀵슬롯에 등록한 종류를 모두 넣으면 등록이 풀린다.
	Inventory->ServerConsumeByItemId(TAG_Test_Rare, 6);
	Inventory->ServerCreateItem(TAG_Test_Heal, 2);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 0));
	const int32 HealSlot = FindSlotOf(*Inventory, TAG_Test_Heal);
	FPDInventoryCommand PutHeal;
	PutHeal.Type = EPDInventoryCommandType::PutIntoContainer;
	PutHeal.SourceSlot = HealSlot;
	PutHeal.ExpectedSourceId = Inventory->GetContainer().FindBySlot(HealSlot)->InstanceId;
	PutHeal.ExpectedSourceQuantity = 2;
	TestTrue(TEXT("회복품을 모두 넣는다."), Execute(PutHeal) == EPDInventoryCommandStatus::Applied);
	TestFalse(TEXT("보유량이 0이라 등록이 풀린다."), Inventory->GetQuickslotItemId(0).IsValid());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryLootCorpseTest,
	"PADO.Inventory.Loot.Corpse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryLootCorpseTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Victim = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	ATPSCharacterBase* Looter = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(150.0f, 0.0f, 0.0f)) : nullptr;
	UPDInventoryComponent* LooterInventory = UPDInventoryComponent::FindForPawn(Looter);
	APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
	UPDInventoryCommandComponent* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	UPDCorpseLootComponent* Corpse = Victim ? Victim->GetCorpseLootComponent() : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Victim) ||
		!TestNotNull(TEXT("뒤지는 플레이어의 인벤토리가 있다."), LooterInventory) ||
		!TestNotNull(TEXT("명령 컴포넌트를 가진 컨트롤러를 만든다."), Commands) ||
		!TestNotNull(TEXT("몸에 시체 보관함이 있다."), Corpse) ||
		!TestTrue(TEXT("뒤지는 몸이 무기를 들 수 있다."), PDCharacterTestUtils::ConfigureHolderSocket(Looter)))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	LooterInventory->SetCatalogOverride(Items.World.Catalog);
	Corpse->SetCatalogOverride(Items.World.Catalog);
	Controller->PlayerState = Looter->GetPlayerState();
	Controller->SetPawn(Looter);
	Looter->Controller = Controller;
	APlayerState* Viewer = Looter->GetPlayerState();
	FPDInteractionContextStruct LooterContext;
	LooterContext.Instigator = Looter;

	// 무기를 들고, 회복품을 3번에 등록해 둔 채 죽는다.
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.World.Rifle, MakeInstance(Items.World.Rifle->ItemId, 1, 4));
	TestTrue(TEXT("무기를 줍는다."), Victim->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr));
	if (UPDWeaponMagazineComponent* Magazine = Rifle->GetMagazineComponent())
	{
		Magazine->InitializeMagazineWithAmmo(5, FGameplayTag());
	}
	Inventory->ServerCreateItem(TAG_Test_Material, 15);
	Inventory->ServerCreateItem(TAG_Test_Heal, 2);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 0));
	TestNull(TEXT("살아 있는 몸은 상호작용 대상이 아니다."), UPDInteractionComponent::FindInteractable(Victim, LooterContext));

	TestTrue(TEXT("죽는다."), Victim->GetHealthComponent()->Kill(nullptr, nullptr));

	// 소지품은 손의 무기까지 시체에 남는다.
	TestTrue(TEXT("시체가 된다."), Corpse->IsCorpse());
	TestEqual(TEXT("인벤토리가 빈다."), Inventory->GetContainer().GetUsedSlotCount(), 0);
	TestEqual(TEXT("장착칸이 빈다."), Inventory->GetEquipment().GetUsedSlotCount(), 0);
	TestFalse(TEXT("퀵슬롯 등록이 풀린다."), Inventory->GetQuickslotItemId(0).IsValid());
	TestEqual(TEXT("장착칸 선택이 풀린다."), Inventory->GetSelectedEquipmentSlot(), static_cast<int32>(INDEX_NONE));
	TestNull(TEXT("손이 빈다."), Victim->GetHeldItemComponent()->GetHeldItem());
	TestTrue(TEXT("손의 무기 액터는 떨어지지 않고 없어진다."), Rifle->IsActorBeingDestroyed());
	TestEqual(TEXT("바닥에 무기가 생기지 않는다."), FindGroundItems(World, Items.World.Rifle->ItemId).Num(), 0);
	TestEqual(TEXT("일반 재료 15개가 시체에 있다."), Corpse->GetContainer().CountByItemId(TAG_Test_Material), 15);
	TestEqual(TEXT("회복품 2개가 시체에 있다."), Corpse->GetContainer().CountByItemId(TAG_Test_Heal), 2);
	TestEqual(TEXT("장착칸의 무기가 첫 칸이다."), FindLootSlotOf(*Corpse, Items.World.Rifle->ItemId), 0);
	const FPDItemInstance* CorpseRifle = Corpse->GetContainer().FindBySlot(0);
	TestTrue(TEXT("시체의 무기는 장전 탄 5발을 갖는다."), CorpseRifle && CorpseRifle->LoadedAmmo == 5);
	const FGuid RifleId = CorpseRifle ? CorpseRifle->InstanceId : FGuid();

	// 죽은 몸은 아무것도 열지 않고, 산 사람은 시체를 찾아 바로 연다.
	FPDInteractionContextStruct VictimContext;
	VictimContext.Instigator = Victim;
	TestNull(TEXT("죽은 몸은 시체를 열지 않는다."), UPDInteractionComponent::FindInteractable(Victim, VictimContext));
	TestTrue(TEXT("시체 보관함이 상호작용 대상이다."), UPDInteractionComponent::FindInteractable(Victim, LooterContext) == Corpse);
	AActor* Found = nullptr;
	UPrimitiveComponent* AimedComponent = nullptr;
	TestTrue(TEXT("래그돌이어도 시체를 찾는다."),
		Looter->GetInteractionComponent()->FindInteractionTarget(Found, AimedComponent) && Found == Victim);
	TestTrue(TEXT("상호작용하면 바로 열린다."), Looter->GetInteractionComponent()->InteractWithTarget(Victim, nullptr));
	TestTrue(TEXT("연 컨테이너가 시체다."), Commands->GetOpenedContainer() == Corpse);
	TestFalse(TEXT("연 직후에는 무기의 정체를 모른다."), Corpse->IsRevealedFor(Viewer, RifleId));

	// 정체를 확인하면 가져온다. 무기는 장전 탄 그대로 빈 장착칸에 들어간다.
	RevealAll(*World, *Corpse, Viewer);
	TestTrue(TEXT("하나씩 확인해 모두 안다."), Corpse->IsRevealedFor(Viewer, RifleId));
	FPDInventoryCommand TakeRifle = MakeTake(*Corpse, 0);
	TakeRifle.Type = EPDInventoryCommandType::TakeFromContainerToEquipment;
	TestTrue(TEXT("무기를 가져온다."),
		LooterInventory->ServerExecuteContainerCommand(TakeRifle, *Corpse).Status == EPDInventoryCommandStatus::Applied);
	FPDItemInstance LootedRifle;
	TestTrue(TEXT("장전 탄 5발 그대로 장착칸에 있다."),
		LooterInventory->GetEquippedItem(0, LootedRifle) && LootedRifle.InstanceId == RifleId && LootedRifle.LoadedAmmo == 5);

	// 주민 시체: 몸이 아닌 액터도 컴포넌트를 붙이면 된다. 테이블은 시체가 될 때 한 번만 굴린다.
	UPDLootTable* ResidentTable = NewObject<UPDLootTable>(GetTransientPackage());
	FPDLootRoll& ResidentRoll = ResidentTable->Rolls.AddDefaulted_GetRef();
	ResidentRoll.MaxPicks = 0;
	FPDLootEntry& ResidentMaterial = ResidentRoll.Pool.AddDefaulted_GetRef();
	ResidentMaterial.ItemId = TAG_Test_Material;
	FPDLootEntry& ResidentHeal = ResidentRoll.Pool.AddDefaulted_GetRef();
	ResidentHeal.ItemId = TAG_Test_Heal;
	ResidentHeal.MinCount = 2;
	ResidentHeal.MaxCount = 2;

	AActor* Resident = World->SpawnActor<AActor>();
	USceneComponent* ResidentRoot = NewObject<USceneComponent>(Resident);
	Resident->SetRootComponent(ResidentRoot);
	ResidentRoot->RegisterComponent();
	Resident->SetActorLocation(FVector(150.0f, 150.0f, 0.0f));
	UPDCorpseLootComponent* ResidentCorpse = NewObject<UPDCorpseLootComponent>(Resident);
	ResidentCorpse->SetLootTable(ResidentTable);
	ResidentCorpse->SetCatalogOverride(Items.World.Catalog);
	ResidentCorpse->RegisterComponent();
	TestEqual(TEXT("살아 있는 동안에는 전리품이 없다."), ResidentCorpse->GetContainer().GetUsedSlotCount(), 0);
	TestNull(TEXT("살아 있는 동안에는 열 수 없다."), UPDInteractionComponent::FindInteractable(Resident, LooterContext));
	TestTrue(TEXT("죽으면 시체가 된다."), ResidentCorpse->ServerBecomeCorpse());
	TestEqual(TEXT("일반 재료 1개를 담는다."), ResidentCorpse->GetContainer().CountByItemId(TAG_Test_Material), 1);
	TestEqual(TEXT("회복품 2개를 담는다."), ResidentCorpse->GetContainer().CountByItemId(TAG_Test_Heal), 2);
	TestFalse(TEXT("두 번 시체가 되지 않는다."), ResidentCorpse->ServerBecomeCorpse());
	TestEqual(TEXT("다시 굴리지 않는다."), ResidentCorpse->GetContainer().CountByItemId(TAG_Test_Material), 1);
	TestTrue(TEXT("주민 시체도 상호작용 대상이다."),
		UPDInteractionComponent::FindInteractable(Resident, LooterContext) == ResidentCorpse);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	/** 창고 요청이다. 원본은 요청 종류에 맞는 곳(창고·인벤토리·장착칸), 대상은 창고 칸에서 기대값을 읽는다. */
	FPDInventoryCommand MakeStashCommand(
		const UPDInventoryComponent& Inventory,
		EPDInventoryCommandType Type,
		int32 SourceSlot,
		int32 TargetSlot = INDEX_NONE,
		int32 Quantity = 0)
	{
		const FPDItemContainer& SourceContainer =
			Type == EPDInventoryCommandType::PutIntoStash ? Inventory.GetContainer()
			: Type == EPDInventoryCommandType::PutEquipmentIntoStash ? Inventory.GetEquipment()
			: Inventory.GetStash();
		FPDInventoryCommand Command;
		Command.Type = Type;
		Command.SourceSlot = SourceSlot;
		Command.TargetSlot = TargetSlot;
		Command.Quantity = Quantity;
		if (const FPDItemInstance* Source = SourceContainer.FindBySlot(SourceSlot))
		{
			Command.ExpectedSourceId = Source->InstanceId;
			Command.ExpectedSourceQuantity = Source->Quantity;
		}
		const bool bTargetInStash = Type == EPDInventoryCommandType::SwapInStash || Type == EPDInventoryCommandType::MergeInStash;
		if (const FPDItemInstance* Target = bTargetInStash ? Inventory.GetStash().FindBySlot(TargetSlot) : nullptr)
		{
			Command.ExpectedTargetId = Target->InstanceId;
		}
		return Command;
	}

	/** 두 항목 목록이 칸·아이템까지 같은가. */
	bool SameEntries(const TArray<FPDItemContainerEntry>& A, const TArray<FPDItemContainerEntry>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (A[Index].SlotIndex != B[Index].SlotIndex || !(A[Index].Item == B[Index].Item))
			{
				return false;
			}
		}
		return true;
	}

	/** 이 종류가 있는 첫 창고 칸이다. 없으면 INDEX_NONE이다. */
	int32 FindStashSlotOf(const UPDInventoryComponent& Inventory, FGameplayTag ItemId)
	{
		for (const FPDItemContainerEntry& Entry : Inventory.GetStash().GetEntries())
		{
			if (Entry.Item.ItemId == ItemId)
			{
				return Entry.SlotIndex;
			}
		}
		return INDEX_NONE;
	}

	/** 창고지기 역할의 액터다. 충돌체가 없어 거리는 액터 위치로 잰다. */
	UPDStashAccessComponent* SpawnStashKeeper(UWorld* World, const FVector& Location)
	{
		AActor* Keeper = World ? World->SpawnActor<AActor>() : nullptr;
		if (!Keeper)
		{
			return nullptr;
		}
		USceneComponent* Root = NewObject<USceneComponent>(Keeper);
		Keeper->SetRootComponent(Root);
		Root->RegisterComponent();
		Keeper->SetActorLocation(Location);
		UPDStashAccessComponent* Access = NewObject<UPDStashAccessComponent>(Keeper);
		Access->RegisterComponent();
		return Access;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryStashCommandsTest,
	"PADO.Inventory.Stash.Commands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryStashCommandsTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
	UPDInventoryCommandComponent* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	UPDStashAccessComponent* Access = SpawnStashKeeper(World, FVector(150.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("명령 컴포넌트를 가진 컨트롤러를 만든다."), Commands) ||
		!TestNotNull(TEXT("창고지기를 만든다."), Access))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Controller->PlayerState = Body->GetPlayerState();
	Controller->SetPawn(Body);
	Body->Controller = Controller;
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	auto Execute = [Inventory](const FPDInventoryCommand& Command)
	{
		return Inventory->ServerExecuteStashCommand(Command).Status;
	};

	TestEqual(TEXT("창고는 200칸이다."), Inventory->GetStashSlotCapacity(), 200);
	TestTrue(TEXT("창고는 무게 제한이 없다."), Inventory->GetStash().HasUnlimitedWeight());

	// 창고를 열지 않으면 창고 요청은 처리하지 않는다.
	Inventory->ServerCreateItem(TAG_Test_Material, 15);
	Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::PutIntoStash, 0));
	TestEqual(TEXT("창고를 열지 않으면 넣지 않는다."), Inventory->CountInStash(TAG_Test_Material), 0);

	// 창고지기로 열면 명령 컴포넌트로 넣을 수 있다.
	FPDInteractionContextStruct Context;
	Context.Instigator = Body;
	TestTrue(TEXT("창고지기가 상호작용 대상이다."), UPDInteractionComponent::FindInteractable(Access->GetOwner(), Context) == Access);
	TestTrue(TEXT("상호작용하면 창고가 열린다."), Body->GetInteractionComponent()->InteractWithTarget(Access->GetOwner(), nullptr));
	TestTrue(TEXT("연 창고지기다."), Commands->GetOpenedStashAccess() == Access);
	const FGuid MaterialId = Inventory->GetContainer().FindBySlot(0)->InstanceId;
	Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::PutIntoStash, 0, 5));
	const FPDItemInstance* Stored = Inventory->GetStash().FindBySlot(5);
	TestTrue(TEXT("고른 빈 칸에 같은 ID로 들어간다."), Stored && Stored->InstanceId == MaterialId && Stored->Quantity == 15);
	TestNull(TEXT("인벤토리에서 빠진다."), Inventory->GetContainer().FindBySlot(0));

	// 창고 안 정리: 옮기기, 나누기, 합치기, 바꾸기.
	TestTrue(TEXT("빈 칸으로 옮긴다."),
		Execute(MakeStashCommand(*Inventory, EPDInventoryCommandType::MoveInStash, 5, 0)) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("5개를 나눈다."),
		Execute(MakeStashCommand(*Inventory, EPDInventoryCommandType::SplitInStash, 0, INDEX_NONE, 5)) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("나눈 묶음은 첫 빈 칸이다."), Inventory->GetStash().FindBySlot(1) && Inventory->GetStash().FindBySlot(1)->Quantity == 5);
	TestTrue(TEXT("같은 종류로 합친다."),
		Execute(MakeStashCommand(*Inventory, EPDInventoryCommandType::MergeInStash, 1, 0)) == EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("합치면 15개다."), Inventory->GetStash().FindBySlot(0)->Quantity, 15);
	Inventory->ServerCreateInStash(TAG_Test_Rare, 1);
	const int32 RareSlot = FindStashSlotOf(*Inventory, TAG_Test_Rare);
	TestTrue(TEXT("다른 아이템과 바꾼다."),
		Execute(MakeStashCommand(*Inventory, EPDInventoryCommandType::SwapInStash, RareSlot, 0)) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("자리가 바뀐다."),
		Inventory->GetStash().FindBySlot(0)->ItemId == TAG_Test_Rare && Inventory->GetStash().FindBySlot(RareSlot)->ItemId == TAG_Test_Material);
	FPDInventoryCommand Stale = MakeStashCommand(*Inventory, EPDInventoryCommandType::MoveInStash, 0, 10);
	Stale.ExpectedSourceQuantity += 1;
	TestTrue(TEXT("바뀐 원본은 Stale이다."), Execute(Stale) == EPDInventoryCommandStatus::Stale);

	// 꺼내기: 빈 슬롯을 고르면 그 자리다.
	TestTrue(TEXT("재료를 인벤토리 3번 슬롯으로 꺼낸다."),
		Execute(MakeStashCommand(*Inventory, EPDInventoryCommandType::TakeFromStash, RareSlot, 3)) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("3번 슬롯에 같은 ID로 온다."),
		Inventory->GetContainer().FindBySlot(3) && Inventory->GetContainer().FindBySlot(3)->InstanceId == MaterialId);

	// 무기: 손에 든 무기를 넣으면 장전 탄을 지닌 채 손이 빈다. 꺼내면 빈 장착칸에 넣고 바로 든다.
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.World.Rifle, MakeInstance(Items.World.Rifle->ItemId, 1, 4));
	TestTrue(TEXT("무기를 줍는다."), Body->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr));
	if (UPDWeaponMagazineComponent* Magazine = Rifle->GetMagazineComponent())
	{
		Magazine->InitializeMagazineWithAmmo(6, FGameplayTag());
	}
	const FGuid RifleId = Rifle->GetItemInstance().InstanceId;
	TestTrue(TEXT("손에 든 무기를 창고에 넣는다."),
		Execute(MakeStashCommand(*Inventory, EPDInventoryCommandType::PutEquipmentIntoStash, 0)) == EPDInventoryCommandStatus::Applied);
	TestNull(TEXT("손이 빈다."), Hand->GetHeldItem());
	TestTrue(TEXT("넣은 무기의 액터는 없어진다."), Rifle->IsActorBeingDestroyed());
	const int32 RifleStashSlot = FindStashSlotOf(*Inventory, Items.World.Rifle->ItemId);
	const FPDItemInstance* StashRifle = RifleStashSlot != INDEX_NONE ? Inventory->GetStash().FindBySlot(RifleStashSlot) : nullptr;
	TestTrue(TEXT("창고의 무기는 장전 탄 6발을 갖는다."), StashRifle && StashRifle->InstanceId == RifleId && StashRifle->LoadedAmmo == 6);
	TestTrue(TEXT("무기를 장착칸으로 꺼낸다."),
		Execute(MakeStashCommand(*Inventory, EPDInventoryCommandType::TakeFromStashToEquipment, RifleStashSlot)) == EPDInventoryCommandStatus::Applied);
	TestTrue(TEXT("빈손이었으니 바로 든다."),
		Hand->GetHeldItem() && Hand->GetHeldItem()->GetItemInstance().InstanceId == RifleId);
	TestEqual(TEXT("장전 탄 그대로다."), EquippedAmmo(*Inventory, 0), 6);

	// 퀘스트: 인벤토리부터 쓰고 모자란 만큼 창고에서 쓴다. 모자라면 아무것도 쓰지 않는다.
	Inventory->ServerCreateInStash(TAG_Test_Material, 10);
	const int32 InInventory = Inventory->CountByItemId(TAG_Test_Material);
	const int32 InStash = Inventory->CountInStash(TAG_Test_Material);
	TestEqual(TEXT("합한 수량이다."), Inventory->CountIncludingStash(TAG_Test_Material), InInventory + InStash);
	TestTrue(TEXT("모자라면 쓰지 않는다."),
		Inventory->ServerConsumeFromInventoryThenStash(TAG_Test_Material, InInventory + InStash + 1) == EPDItemContainerResult::NotEnoughQuantity);
	TestEqual(TEXT("인벤토리는 그대로다."), Inventory->CountByItemId(TAG_Test_Material), InInventory);
	TestTrue(TEXT("인벤토리보다 5개 많이 쓴다."),
		IsSuccess(Inventory->ServerConsumeFromInventoryThenStash(TAG_Test_Material, InInventory + 5)));
	TestEqual(TEXT("인벤토리부터 다 쓴다."), Inventory->CountByItemId(TAG_Test_Material), 0);
	TestEqual(TEXT("나머지는 창고에서 쓴다."), Inventory->CountInStash(TAG_Test_Material), InStash - 5);
	const int32 StashSlotsBefore = Inventory->GetStash().GetUsedSlotCount();
	TestTrue(TEXT("보상은 창고로 간다."), IsSuccess(Inventory->ServerCreateInStash(TAG_Test_Material, 25)));
	TestTrue(TEXT("스택 한도를 넘으면 나눠 담는다."), Inventory->GetStash().GetUsedSlotCount() >= StashSlotsBefore + 1);

	// 200칸이 차면 넣지 않고 둘 다 그대로다.
	while (Inventory->GetStash().GetUsedSlotCount() < Inventory->GetStashSlotCapacity())
	{
		if (!IsSuccess(Inventory->ServerCreateInStash(TAG_Test_Rare, 1)))
		{
			break;
		}
	}
	TestEqual(TEXT("창고가 찬다."), Inventory->GetStash().GetUsedSlotCount(), 200);
	Inventory->ServerCreateItem(TAG_Test_Rare, 1);
	const int32 RareInventorySlot = FindSlotOf(*Inventory, TAG_Test_Rare);
	TestTrue(TEXT("찬 창고에는 넣지 않는다."),
		Execute(MakeStashCommand(*Inventory, EPDInventoryCommandType::PutIntoStash, RareInventorySlot)) == EPDInventoryCommandStatus::Rejected);
	TestTrue(TEXT("인벤토리의 아이템은 그대로다."), Inventory->GetContainer().FindBySlot(RareInventorySlot) != nullptr);

	// 창고는 정거장의 것이다. 죽어도 시체로 가지 않는다.
	const int32 StashCount = Inventory->GetStash().GetUsedSlotCount();
	TestTrue(TEXT("죽는다."), Body->GetHealthComponent()->Kill(nullptr, nullptr));
	TestEqual(TEXT("창고는 그대로다."), Inventory->GetStash().GetUsedSlotCount(), StashCount);
	TestEqual(TEXT("인벤토리는 시체로 간다."), Inventory->GetContainer().GetUsedSlotCount(), 0);
	AdvanceWorldTime(*World, 0.3f);
	TestNull(TEXT("죽으면 다음 검사에서 창고가 닫힌다."), Commands->GetOpenedStashAccess());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDInventoryStashDiscardTest, "PADO.Inventory.Stash.Discard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryStashDiscardTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	auto* Body = SpawnPicker(World, Items.World.Catalog, Inventory);
	auto* Controller = World->SpawnActor<APDPlayerController>();
	Controller->PlayerState = Body->GetPlayerState(); Controller->SetPawn(Body); Body->Controller = Controller;
	auto* Station = World->SpawnActor<APDStationGameState>(); World->SetGameState(Station);
	SetExchangeAllowed(*Station, Body->GetPlayerState(), true);
	auto* Commands = Controller->GetInventoryCommandComponent();
	auto* Access = SpawnStashKeeper(World, FVector(150.f, 0.f, 0.f));
	auto* Trash = Station->GetStationTrash(); Trash->SetCatalogOverride(Items.World.Catalog);
	Inventory->ServerAddToStash(MakeInstance(TAG_Test_Material, 15));
	const int32 Slot = FindStashSlotOf(*Inventory, TAG_Test_Material);
	auto Drop = MakeStashCommand(*Inventory, EPDInventoryCommandType::DropFromStash, Slot, INDEX_NONE, 4);
	Commands->SubmitCommand(Drop);
	TestEqual(TEXT("Unopened stash cannot discard"), Inventory->CountInStash(TAG_Test_Material), 15);
	TestTrue(TEXT("Open actual stash endpoint"), Commands->ServerOpenStash(Access));
	auto Stale = Drop; Stale.ExpectedSourceId = FGuid::NewGuid(); Commands->SubmitCommand(Stale);
	TestEqual(TEXT("Stale item cannot enter trash"), Trash->GetContainer().CountByItemId(TAG_Test_Material), 0);
	Commands->SubmitCommand(Drop);
	TestEqual(TEXT("Discard subtracts only requested stash quantity"), Inventory->CountInStash(TAG_Test_Material), 11);
	TestEqual(TEXT("Discard reaches the shared station trash"), Trash->GetContainer().CountByItemId(TAG_Test_Material), 4);
	TestEqual(TEXT("Discard does not route through carried storage"), Inventory->CountByItemId(TAG_Test_Material), 0);
	const int32 Revision = Inventory->GetRevision();
	// Use nonstacking items in every slot; the discarded material must have no merge room either.
	FPDItemContainer FullTrash(Trash->GetContainer().GetSlotCapacity(), FPDItemContainer::UnlimitedWeight);
	while (FullTrash.GetUsedSlotCount() < FullTrash.GetSlotCapacity())
		check(FullTrash.TryAddAll(MakeInstance(TAG_Test_Rare, 1), *Items.World.Catalog) == EPDItemContainerResult::Success);
	Trash->ServerCommitContainer(MoveTemp(FullTrash));
	const auto Result = Inventory->ServerExecuteStashCommand(
		MakeStashCommand(*Inventory, EPDInventoryCommandType::DropFromStash, Slot, INDEX_NONE, 3));
	TestTrue(TEXT("Full station trash reports failure"), Result.Status == EPDInventoryCommandStatus::StationTrashFull);
	TestEqual(TEXT("Rejected destination preserves source quantity"), Inventory->CountInStash(TAG_Test_Material), 11);
	TestEqual(TEXT("Rejected destination preserves revision"), Inventory->GetRevision(), Revision);
	SetExchangeAllowed(*Station, Body->GetPlayerState(), false);
	Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::DropFromStash, Slot, INDEX_NONE, 1));
	TestEqual(TEXT("Ready lock preserves stash"), Inventory->CountInStash(TAG_Test_Material), 11);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryStashWithInventoryTest,
	"PADO.Inventory.Stash.OpenWithInventory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryStashWithInventoryTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
	UPDInventoryCommandComponent* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	// 손이 닿지 않는 먼 곳에 둔다. 인벤토리와 함께 여는 창고(거점·정거장)는 거리를 보지 않는다.
	UPDStashAccessComponent* Access = SpawnStashKeeper(World, FVector(5000.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("명령 컴포넌트를 가진 컨트롤러를 만든다."), Commands) ||
		!TestNotNull(TEXT("창고지기를 만든다."), Access))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Controller->PlayerState = Body->GetPlayerState();
	Controller->SetPawn(Body);
	Body->Controller = Controller;

	// 설정이 꺼진 창고만 있으면(레이드 등) 인벤토리를 열어도 창고는 열리지 않는다.
	TestNull(TEXT("인벤토리와 함께 여는 창고가 없다."), UPDStashAccessComponent::FindInventoryStash(World));
	Commands->RequestOpenInventoryStash();
	TestFalse(TEXT("설정이 없으면 창고를 열지 않는다."), Commands->IsStashOpen());
	TestFalse(TEXT("멀리 있는 일반 창고는 거리 검사에 걸린다."), Commands->CanAccessStash(*Access));

	// 거점·정거장 창고는 인벤토리와 함께 멀리서도 열리고, 거리 검사로 닫히지 않는다.
	Access->SetOpenWithInventory(true);
	TestTrue(TEXT("이 월드의 인벤토리 창고를 찾는다."), UPDStashAccessComponent::FindInventoryStash(World) == Access);
	Commands->RequestOpenInventoryStash();
	TestTrue(TEXT("멀리서도 인벤토리와 함께 창고가 열린다."), Commands->GetOpenedStashAccess() == Access);
	AdvanceWorldTime(*World, 0.3f);
	TestTrue(TEXT("거리 검사로 닫히지 않는다."), Commands->IsStashOpen());

	// 열린 창고에는 명령 컴포넌트로 넣을 수 있다. 칸을 고르지 않으면 빈 칸에 자동으로 넣는다(검색 보기에서 놓기).
	Inventory->ServerCreateItem(TAG_Test_Material, 3);
	Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::PutIntoStash, 0));
	TestEqual(TEXT("빈 칸에 자동으로 넣는다."), Inventory->CountInStash(TAG_Test_Material), 3);

	// 정렬: 나뉜 같은 아이템 묶음을 합치고 0번 칸부터 빈틈없이 다시 채운다.
	Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::SplitInStash, FindStashSlotOf(*Inventory, TAG_Test_Material), INDEX_NONE, 1));
	const FPDItemContainerEntry* LooseStack = Inventory->GetStash().GetEntries().FindByPredicate(
		[](const FPDItemContainerEntry& Entry) { return Entry.Item.ItemId == TAG_Test_Material && Entry.Item.Quantity == 1; });
	if (TestNotNull(TEXT("나뉜 묶음이 생긴다."), LooseStack))
	{
		Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::MoveInStash, LooseStack->SlotIndex, 20));
	}
	Inventory->ServerCreateInStash(TAG_Test_Rare, 1);
	FPDInventoryCommand Sort;
	Sort.Type = EPDInventoryCommandType::SortStash;
	Commands->SubmitCommand(Sort);
	const TArray<FPDItemContainerEntry>& Sorted = Inventory->GetStash().GetEntries();
	TestEqual(TEXT("같은 아이템 묶음을 합친다."), Sorted.Num(), 2);
	TestTrue(TEXT("앞칸부터 빈틈없이 채운다."), Inventory->GetStash().FindBySlot(0) && Inventory->GetStash().FindBySlot(1) && !Inventory->GetStash().FindBySlot(20));
	TestEqual(TEXT("합친 재료 수량은 그대로다."), Inventory->CountInStash(TAG_Test_Material), 3);
	TestTrue(TEXT("종류 순서: 무기 → 장비 → 탄약 → 소모품 → 재료 → 기타"),
		UPDInventoryComponent::GetSortCategory(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Weapon"), false)) <
		UPDInventoryComponent::GetSortCategory(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo"), false)) &&
		UPDInventoryComponent::GetSortCategory(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo"), false)) <
		UPDInventoryComponent::GetSortCategory(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable"), false)) &&
		UPDInventoryComponent::GetSortCategory(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable"), false)) <
		UPDInventoryComponent::GetSortCategory(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Material"), false)) &&
		UPDInventoryComponent::GetSortCategory(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Material"), false)) <
		UPDInventoryComponent::GetSortCategory(TAG_Test_Material));

	Commands->CloseContainer();
	Sort.Type = EPDInventoryCommandType::SortStash;
	const int32 RevisionBeforeClosedSort = Inventory->GetRevision();
	Commands->SubmitCommand(Sort);
	TestEqual(TEXT("창고가 닫혀 있으면 정렬하지 않는다."), Inventory->GetRevision(), RevisionBeforeClosedSort);
	TestFalse(TEXT("인벤토리를 닫으면 창고도 닫힌다."), Commands->IsStashOpen());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

namespace PDInventoryTests
{
	/** 정거장 준비 상태를 재현한다. 실제 준비 전환은 정거장 코어가 한다. */
	void SetStationReady(APDStationGameState& Station, APlayerState* Player, const bool bReady)
	{
		const FStructProperty* Property = FindFProperty<FStructProperty>(
			APDStationGameState::StaticClass(), TEXT("Snapshot"));
		check(Property);
		FPDStationSnapshot* Snapshot = Property->ContainerPtrToValuePtr<FPDStationSnapshot>(&Station);
		Snapshot->Participants.Reset();
		FPDStationParticipant& Participant = Snapshot->Participants.AddDefaulted_GetRef();
		Participant.PlayerState = Player;
		Participant.bReady = bReady;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryServiceSessionTest,
	"PADO.Inventory.Service.Session",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryServiceSessionTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
	UPDInventoryCommandComponent* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	APDServiceNPC* Near = World ? World->SpawnActor<APDServiceNPC>(FVector(150.0f, 0.0f, 0.0f), FRotator::ZeroRotator) : nullptr;
	APDServiceNPC* Far = World ? World->SpawnActor<APDServiceNPC>(FVector(5000.0f, 0.0f, 0.0f), FRotator::ZeroRotator) : nullptr;
	// 몸 겉면까지 약 2.26m: 공통 손 닿는 거리(2.5m) 안이지만 NPC 대화 거리(2m) 밖이다.
	APDServiceNPC* Beyond = World ? World->SpawnActor<APDServiceNPC>(FVector(0.0f, 260.0f, 0.0f), FRotator::ZeroRotator) : nullptr;
	UPDStashAccessComponent* Access = SpawnStashKeeper(World, FVector(5000.0f, 300.0f, 0.0f));
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("명령 컴포넌트를 가진 컨트롤러를 만든다."), Commands) ||
		!TestNotNull(TEXT("서비스 NPC를 만든다."), Near) ||
		!TestNotNull(TEXT("먼 서비스 NPC를 만든다."), Far) ||
		!TestNotNull(TEXT("창고지기를 만든다."), Access))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Controller->PlayerState = Body->GetPlayerState();
	Controller->SetPawn(Body);
	Body->Controller = Controller;
	Access->SetOpenWithInventory(true);
	int32 ServiceChanges = 0;
	Commands->OnOpenedServiceChanged.AddLambda([&ServiceChanges]() { ++ServiceChanges; });

	// 거점·레이드(정거장이 아님)에서는 준비 잠금이 없다. NPC는 손이 닿는 거리에서 상호작용으로 연다.
	TestFalse(TEXT("정거장이 아니면 잠기지 않는다."), Commands->IsStationServiceLocked());
	FPDInteractionContextStruct Context;
	Context.Instigator = Body;
	TestTrue(TEXT("살아 있는 플레이어는 NPC와 상호작용할 수 있다."), IPDInteractable::Execute_CanInteract(Near, Context));
	TestFalse(TEXT("NPC 대화 거리 밖이면 상호작용할 수 없다."), Beyond && IPDInteractable::Execute_CanInteract(Beyond, Context));
	TestFalse(TEXT("먼 NPC는 열리지 않는다."), IPDInteractable::Execute_Interact(Far, Context));
	TestTrue(TEXT("가까운 NPC는 상호작용으로 열린다."), IPDInteractable::Execute_Interact(Near, Context));
	TestTrue(TEXT("연 NPC가 이 플레이어의 서비스로 기록된다."), Commands->GetOpenedService() == Near);
	TestEqual(TEXT("열림을 화면에 알린다."), ServiceChanges, 1);

	// 인벤토리의 창고 열람은 아래 NPC 서비스와 독립적으로 열린다.
	Commands->RequestOpenInventoryStash();
	TestTrue(TEXT("창고가 열린다."), Commands->IsStashOpen());
	TestTrue(TEXT("창고를 열어도 아래 NPC 서비스는 유지된다."), Commands->GetOpenedService() == Near);
	Commands->CloseInventoryStorage();
	TestFalse(TEXT("인벤토리를 닫으면 창고 열람만 끝난다."), Commands->IsStashOpen());
	TestTrue(TEXT("인벤토리를 닫아도 NPC 서비스는 유지된다."), Commands->GetOpenedService() == Near);
	Commands->CloseContainer();

	// NPC 창을 쓰는 동안에는 창고 세션을 열지 않아도 인벤토리 창고(정거장·거점)에 넣고 꺼낸다. 창고 세션은 열리지 않는다.
	Inventory->ServerCreateItem(TAG_Test_Material, 2);
	TestTrue(TEXT("다시 연다."), Commands->ServerOpenService(Near));
	const int32 StashBefore = Inventory->CountInStash(TAG_Test_Material);
	Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::PutIntoStash, FindSlotOf(*Inventory, TAG_Test_Material)));
	TestEqual(TEXT("NPC 창을 쓰는 동안 창고에 넣는다."), Inventory->CountInStash(TAG_Test_Material), StashBefore + 2);
	TestFalse(TEXT("창고 세션은 열지 않는다(인벤토리 창이 뜨지 않게)."), Commands->IsStashOpen());
	TestTrue(TEXT("NPC 창은 그대로다."), Commands->GetOpenedService() == Near);
	Commands->CloseContainer();
	const int32 StashAfterClose = Inventory->CountInStash(TAG_Test_Material);
	Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::TakeFromStash, FindStashSlotOf(*Inventory, TAG_Test_Material)));
	TestEqual(TEXT("NPC 창을 닫으면 창고 명령을 받지 않는다."), Inventory->CountInStash(TAG_Test_Material), StashAfterClose);

	// 멀어지면 접근 검사에서 닫힌다.
	TestTrue(TEXT("다시 연다."), Commands->ServerOpenService(Near));
	Near->SetActorLocation(FVector(3000.0f, 0.0f, 0.0f));
	AdvanceWorldTime(*World, 0.3f);
	TestNull(TEXT("멀어지면 NPC 창이 닫힌다."), Commands->GetOpenedService());
	Near->SetActorLocation(FVector(150.0f, 0.0f, 0.0f));

	// 정거장: 출격 준비를 마치면 서비스와 창고를 쓸 수 없다. NPC 대화 창은 열린 채 남고(이유를 보인다), 창고 명령은 거절된다.
	APDStationGameState* Station = World->SpawnActor<APDStationGameState>();
	if (TestNotNull(TEXT("정거장 상태를 만든다."), Station))
	{
		World->SetGameState(Station);
		SetStationReady(*Station, Body->GetPlayerState(), false);
		TestFalse(TEXT("준비 전에는 잠기지 않는다."), Commands->IsStationServiceLocked());
		TestTrue(TEXT("준비 전에는 NPC를 연다."), Commands->ServerOpenService(Near));

		SetStationReady(*Station, Body->GetPlayerState(), true);
		TestTrue(TEXT("준비를 마치면 잠긴다."), Commands->IsStationServiceLocked());
		AdvanceWorldTime(*World, 0.3f);
		TestTrue(TEXT("준비를 마쳐도 NPC 대화 창은 열린 채 남는다."), Commands->GetOpenedService() == Near);
		const int32 StashWhileReady = Inventory->CountInStash(TAG_Test_Material);
		Commands->SubmitCommand(MakeStashCommand(*Inventory, EPDInventoryCommandType::TakeFromStash, FindStashSlotOf(*Inventory, TAG_Test_Material)));
		TestEqual(TEXT("준비 중에는 NPC 창으로도 창고 명령을 받지 않는다."), Inventory->CountInStash(TAG_Test_Material), StashWhileReady);
		Commands->CloseContainer();
		TestTrue(TEXT("준비 중에도 NPC 대화 창은 연다."), IPDInteractable::Execute_Interact(Near, Context));
		Commands->CloseContainer();
		TestFalse(TEXT("준비 중에는 창고에 접근할 수 없다."), Commands->CanAccessStash(*Access));
		Commands->RequestOpenInventoryStash();
		TestFalse(TEXT("준비 중에는 Tab 창고도 열리지 않는다."), Commands->IsStashOpen());
		TestFalse(TEXT("다른 플레이어의 준비는 나를 잠그지 않는다."),
			UPDInventoryCommandComponent::IsReadyInStation(Station->GetStationSnapshot(), nullptr));

		SetStationReady(*Station, Body->GetPlayerState(), false);
		TestTrue(TEXT("준비를 취소하면 다시 연다."), Commands->ServerOpenService(Near));
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryTradePanelTest,
	"PADO.Inventory.Service.TradeInventoryPanel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryTradePanelTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) || !TestNotNull(TEXT("인벤토리가 있다."), Inventory))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	// NPC 창 왼쪽 칸은 인벤토리 화면과 같은 격자로 내 가방을 보여 주고, 인벤토리가 바뀌면 다시 그린다.
	UPDTradeInventoryPanel* Panel = CreateWidget<UPDTradeInventoryPanel>(World, UPDTradeInventoryPanel::StaticClass());
	if (!TestNotNull(TEXT("NPC 창 인벤토리 칸을 만든다."), Panel))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Panel->SetInventory(Inventory);
	const TSharedRef<SWidget> Slate = Panel->TakeWidget();
	const auto CountTiles = [Panel]()
	{
		int32 Count = 0;
		for (TObjectIterator<UPDInventoryItemWidget> It; It; ++It)
		{
			Count += It->IsIn(Panel) && It->GetParent() ? 1 : 0;
		}
		return Count;
	};
	TestTrue(TEXT("이 인벤토리를 그린다."), Panel->GetInventory() == Inventory);
	const int32 Before = Inventory->GetEntries().Num();
	TestEqual(TEXT("가방 아이템마다 타일이 있다."), CountTiles(), Before);
	Inventory->ServerCreateItem(TAG_Test_Material, 3);
	TestEqual(TEXT("아이템이 늘면 다시 그린다."), CountTiles(), Inventory->GetEntries().Num());
	TestTrue(TEXT("새 아이템이 칸을 하나 쓴다."), Inventory->GetEntries().Num() == Before + 1);

	// Keep the same fixed grid as the shop instead of stretching cells to fill space.
	if (FApp::CanEverRender())
	{
		const FVector2D DrawSize(560.0f, 640.0f);
		FWidgetRenderer Renderer(false);
		// 첫 그리기로 배치를 정하고, 다음 그리기(틱)에서 칸 너비에 맞춘 뒤 다시 그린다.
		UTextureRenderTarget2D* Target = Renderer.DrawWidget(Slate, DrawSize);
		for (int32 Pass = 0; Target && Pass < 3; ++Pass)
		{
			Renderer.DrawWidget(Target, Slate, DrawSize, 0.016f);
		}
		const UPDInventoryUISettings* UISettings = GetDefault<UPDInventoryUISettings>();
		const float Cell = Panel->GetCellSize();
		const int32 Columns = Panel->GetColumns();
		TestEqual(TEXT("Trade retains the configured grid column count"), Columns, PDInventoryUI::GetPresentation(Panel).GridColumns);
		TestEqual(TEXT("Trade retains the exact configured slot pitch"), Cell, PDInventoryUI::GetPresentation(Panel).CellSize);
		const auto SavePng = [](UTextureRenderTarget2D* RenderTarget, const TCHAR* FileName)
		{
			FBufferArchive Bytes;
			if (RenderTarget && FImageUtils::ExportRenderTarget2DAsPNG(RenderTarget, Bytes))
			{
				const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/NPCTradeScreens");
				IFileManager::Get().MakeDirectory(*Directory, true);
				FFileHelper::SaveArrayToFile(Bytes, *(Directory / FileName));
			}
		};
		SavePng(Target, TEXT("TradeInventoryPanel.png"));

		// 위 가방 쪽은 왼쪽 칸 높이의 TradeInventoryMaxHeightRatio(절반)까지만 커지고 넘치면 스크롤된다.
		// 창고는 그 아래에서 시작해 남은 높이를 쓴다.
		const float Ratio = UISettings->TradeInventoryMaxHeightRatio;
		const auto CheckSplit = [this, Panel, Ratio](const TCHAR* Label, const bool bExpectCapped)
		{
			const UWidget* InventoryView = Panel->GetInventoryArea();
			const UWidget* StashView = Panel->GetStashArea();
			if (!TestTrue(FString::Printf(TEXT("%s: 가방 쪽·창고 쪽 영역이 있다."), Label), InventoryView && StashView))
			{
				return;
			}
			const float PanelHeight = Panel->GetCachedGeometry().GetLocalSize().Y;
			const FGeometry& InventoryGeometry = InventoryView->GetCachedGeometry();
			const FGeometry& StashGeometry = StashView->GetCachedGeometry();
			const float InventoryHeight = InventoryGeometry.GetLocalSize().Y;
			const float Cap = PanelHeight * Ratio;
			const float InventoryBottom = InventoryGeometry.GetAbsolutePosition().Y + InventoryGeometry.GetAbsoluteSize().Y;
			TestTrue(FString::Printf(TEXT("%s: 가방 쪽은 최대 높이를 넘지 않는다(%.0f, 최대 %.0f)."), Label, InventoryHeight, Cap), InventoryHeight <= Cap + 1.0f);
			TestTrue(FString::Printf(TEXT("%s: 창고는 가방 쪽 아래에서 시작한다."), Label), StashGeometry.GetAbsolutePosition().Y >= InventoryBottom - 1.0f);
			TestTrue(FString::Printf(TEXT("%s: 창고 쪽에 남은 높이가 있다(%.0f)."), Label, StashGeometry.GetLocalSize().Y), StashGeometry.GetLocalSize().Y > 0.0f);
			if (bExpectCapped)
			{
				TestTrue(FString::Printf(TEXT("%s: 넘치면 최대 높이에서 멈춘다(%.0f, 최대 %.0f)."), Label, InventoryHeight, Cap), FMath::IsNearlyEqual(InventoryHeight, Cap, 1.5f));
			}
			else
			{
				TestTrue(FString::Printf(TEXT("%s: 가방 쪽은 내용만큼만 차지한다(%.0f < %.0f)."), Label, InventoryHeight, Cap), InventoryHeight < Cap - 1.0f);
			}
		};
		CheckSplit(TEXT("긴 칸"), false);
		const FVector2D ShortSize(DrawSize.X, 300.0f);
		UTextureRenderTarget2D* ShortTarget = Renderer.DrawWidget(Slate, ShortSize);
		for (int32 Pass = 0; ShortTarget && Pass < 3; ++Pass)
		{
			Renderer.DrawWidget(ShortTarget, Slate, ShortSize, 0.016f);
		}
		CheckSplit(TEXT("짧은 칸"), true);
		SavePng(ShortTarget, TEXT("TradeInventoryPanel-Short.png"));
	}

	// 묶음마다 다른 판매 ID다. 같은 종류를 나눠 들어도 섞이지 않는다.
	TSet<FName> StackIds;
	for (const FPDItemContainerEntry& Entry : Inventory->GetEntries())
	{
		StackIds.Add(UPDTradeInventoryPanel::MakeStackId(Entry.Item, Entry.SlotIndex));
	}
	TestEqual(TEXT("묶음마다 판매 ID가 다르다."), StackIds.Num(), Inventory->GetEntries().Num());

	// Current stash uses one scrolling range; serialized legacy page settings do not partition it.
	TestEqual(TEXT("창고는 하나의 스크롤 영역이다."), Panel->GetStashPageCount(), 1);
	const int32 PageCount = UPDStashPageTabsWidget::GetPageCount(*Inventory);
	int32 PageFirst = 0;
	int32 PageSlots = 0;
	UPDStashPageTabsWidget::GetPageRange(*Inventory, PageCount - 1, PageFirst, PageSlots);
	TestTrue(TEXT("스크롤 범위는 창고 전체다."), PageFirst == 0 && PageSlots == Inventory->GetStashSlotCapacity());
	int32 ClampedFirst = 0;
	UPDStashPageTabsWidget::GetPageRange(*Inventory, PageCount + 5, ClampedFirst, PageSlots);
	TestEqual(TEXT("범위 밖 탭은 마지막 탭이다."), ClampedFirst, PageFirst);
	const int32 TilesBeforeStash = CountTiles();
	Inventory->ServerCreateInStash(TAG_Test_Rare, 1);
	TestEqual(TEXT("창고 아이템도 첫 탭에 그린다."), CountTiles(), TilesBeforeStash + 1);
	Panel->SetStashPage(1);
	TestEqual(TEXT("구형 페이지 요청으로 물품이 숨겨지지 않는다."), CountTiles(), TilesBeforeStash + 1);
	Panel->SetStashPage(0);

	// 끌어 놓은 칸으로 실제로 옮긴다: 가방 빈 칸, 가방 → 창고 지정 칸, 창고 → 가방 지정 칸.
	APDPlayerController* Controller = World->SpawnActor<APDPlayerController>();
	UPDInventoryCommandComponent* Commands = Controller ? Controller->GetInventoryCommandComponent() : nullptr;
	UPDStashAccessComponent* Access = SpawnStashKeeper(World, FVector(150.0f, 0.0f, 0.0f));
	if (TestNotNull(TEXT("명령 컴포넌트가 있다."), Commands) && TestNotNull(TEXT("창고지기가 있다."), Access))
	{
		Controller->PlayerState = Body->GetPlayerState();
		Controller->SetPawn(Body);
		Body->Controller = Controller;
		Access->SetOpenWithInventory(true);
		Commands->ServerOpenStash(Access);
		Panel->SetCommands(Commands);
		const int32 MaterialSlot = FindSlotOf(*Inventory, TAG_Test_Material);
		const int32 BagTarget = Inventory->GetBaseSlotCapacity() - 1;
		TestTrue(TEXT("가방 빈 칸으로 옮긴다."), Panel->SubmitMove(EPDTradeDragSource::Inventory, MaterialSlot, EPDTradeDragSource::Inventory, BagTarget));
		TestEqual(TEXT("놓은 가방 칸에 있다."), FindSlotOf(*Inventory, TAG_Test_Material), BagTarget);
		constexpr int32 StashTarget = 37;
		TestTrue(TEXT("가방에서 창고 지정 칸으로 넣는다."), Panel->SubmitMove(EPDTradeDragSource::Inventory, BagTarget, EPDTradeDragSource::Stash, StashTarget));
		TestEqual(TEXT("놓은 창고 칸에 있다."), FindStashSlotOf(*Inventory, TAG_Test_Material), StashTarget);
		constexpr int32 BagReturn = 2;
		TestTrue(TEXT("창고에서 가방 지정 칸으로 꺼낸다."), Panel->SubmitMove(EPDTradeDragSource::Stash, StashTarget, EPDTradeDragSource::Inventory, BagReturn));
		TestEqual(TEXT("놓은 가방 칸에 있다."), FindSlotOf(*Inventory, TAG_Test_Material), BagReturn);
		Commands->CloseContainer();
	}

	// 판매 미리보기: 가방 묶음이 판매 항목이 되고, 가격·크레딧이 없어 확정할 수 없다.
	APDServiceNPC* Supplier = World->SpawnActor<APDServiceNPC>();
	if (TestNotNull(TEXT("보급상인을 만든다."), Supplier))
	{
		Supplier->SetData(GetDefault<UPDUISettings>()->LoadNPCDataTable(), TEXT("NPC_Supplier"));
		const FPDTradeSnapshot Preview = PDServiceNPCUI::MakeSellPreview(*Inventory, *Supplier, 1, World);
		TestTrue(TEXT("판매 미리보기는 올바른 상점 상태다."), UPDTradeViewModel::IsValidSnapshot(Preview) && Preview.bPreviewOnly);
		TestEqual(TEXT("가방·창고 묶음마다 판매 항목이 있다."), Preview.SellableStacks.Num(),
			Inventory->GetEntries().Num() + Inventory->GetStashEntries().Num());

		UPDNPCTradeWidget* Screen = CreateWidget<UPDNPCTradeWidget>(World, UPDNPCTradeWidget::StaticClass());
		UPDTradeViewModel* Model = NewObject<UPDTradeViewModel>(Screen);
		Model->OnNativeRequest.AddLambda([](const FPDTradeRequest&) {});
		Screen->ViewModel = Model;
		Model->SetSnapshot(Preview);
		Panel->SetTradeViewModel(Model);
		const int32 TilesBefore = CountTiles();
		const FPDTradeItem& First = Preview.SellableStacks[0];
		TestTrue(TEXT("더블클릭하면 판매 칸에 올린다."), Screen->SellFromInventory(First.EntryId, First.AvailableQuantity));
		TestTrue(TEXT("판매로 바뀐다."), Model->Mode == EPDTradeMode::Sell);
		TestTrue(TEXT("묶음 전체 수량이 올라간다."), Model->SellLines.Num() == 1 && Model->SellLines[0].Quantity == First.AvailableQuantity);
		TestEqual(TEXT("판매 칸에 다 올린 묶음은 가방에서 빠져 보인다."), CountTiles(), TilesBefore - 1);
		TestTrue(TEXT("다시 올려도 수량이 넘치지 않는다."), Screen->SellFromInventory(First.EntryId, First.AvailableQuantity) &&
			Model->SellLines[0].Quantity == First.AvailableQuantity);
		TestFalse(TEXT("가격이 없는 미리보기는 확정할 수 없다."), Model->CanConfirm());
		if (Preview.SellableStacks.IsValidIndex(1))
		{
			// 끌어 놓은 판매 칸 번호는 화면이 지킨다(앞 칸이 비어도 그 칸에 둔다).
			const FPDTradeItem& Second = Preview.SellableStacks[1];
			TestTrue(TEXT("놓은 판매 칸에 올린다."), Screen->SellFromInventory(Second.EntryId, Second.AvailableQuantity, 5));
			TestEqual(TEXT("판매 줄이 둘이다."), Model->SellLines.Num(), 2);
			TestTrue(TEXT("판매 칸끼리 자리를 바꾼다."), Screen->MoveSaleSlot(Second.EntryId, 0));
			// 판매 칸을 가방에 끌어 놓거나 더블클릭하면 판매 목록에서 빠지고 가방에 돌아온다.
			TestTrue(TEXT("판매 칸에서 가방으로 돌린다."), Screen->ReturnSaleToInventory(Second.EntryId));
			TestEqual(TEXT("판매 줄이 하나 남는다."), Model->SellLines.Num(), 1);
		}
		Model->RemoveSellItem(First.EntryId);
		TestEqual(TEXT("판매 칸에서 빼면 가방에 돌아온다."), CountTiles(), TilesBefore);
		TestTrue(TEXT("빠져 보이는 수량이 없다."), Panel->GetReservedQuantities().IsEmpty());
	}

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryStashSnapshotTest,
	"PADO.Inventory.Stash.Snapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryStashSnapshotTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	ATPSCharacterBase* Other = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0.0f, 300.0f, 0.0f)) : nullptr;
	UPDInventoryComponent* OtherInventory = UPDInventoryComponent::FindForPawn(Other);
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("되살릴 다른 플레이어가 있다."), OtherInventory))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	OtherInventory->SetCatalogOverride(Items.World.Catalog);
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();

	// 인벤토리, 장착칸(손에 든 무기), 퀵슬롯 등록, 창고를 채운다.
	APDWorldItemActor* Rifle = SpawnGroundItem(World, Items.World.Rifle, MakeInstance(Items.World.Rifle->ItemId, 1, 4));
	Body->GetInteractionComponent()->InteractWithTarget(Rifle, nullptr);
	if (UPDWeaponMagazineComponent* Magazine = Rifle->GetMagazineComponent())
	{
		Magazine->InitializeMagazineWithAmmo(5, FGameplayTag());
	}
	Inventory->ServerCreateItem(TAG_Test_Material, 15);
	Inventory->ServerCreateItem(TAG_Test_Heal, 2);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 1));
	Inventory->ServerCreateInStash(TAG_Test_Rare, 1);
	Inventory->ServerCreateInStash(TAG_Test_Bandage, 3);

	const FPDPersonalItemSnapshot Snapshot = Inventory->MakeSnapshot();
	TestEqual(TEXT("버전이 있다."), Snapshot.Version, FPDPersonalItemSnapshot::CurrentVersion);
	TestEqual(TEXT("인벤토리 두 묶음이다."), Snapshot.Inventory.Num(), 2);
	TestEqual(TEXT("장착칸 한 자루다."), Snapshot.Equipment.Num(), 1);
	TestTrue(TEXT("손에 든 무기의 지금 장전 탄을 담는다."), Snapshot.Equipment.Num() == 1 && Snapshot.Equipment[0].Item.LoadedAmmo == 5);
	TestTrue(TEXT("퀵슬롯 등록을 담는다."), Snapshot.Quickslots.IsValidIndex(1) && Snapshot.Quickslots[1] == TAG_Test_Heal);
	TestEqual(TEXT("창고 두 묶음이다."), Snapshot.Stash.Num(), 2);
	FString Error;
	TestTrue(TEXT("만든 스냅샷은 검사를 통과한다."), Inventory->ValidateSnapshot(Snapshot, Error));

	// 다른 플레이어에게 되살리면 같은 내용이다. 손은 비어 있다.
	TestTrue(TEXT("다른 플레이어에게 되살린다."), OtherInventory->ServerApplySnapshot(Snapshot, Error));
	TestTrue(TEXT("인벤토리가 같다."), SameEntries(OtherInventory->GetContainer().GetEntries(), Inventory->GetContainer().GetEntries()));
	TestTrue(TEXT("창고가 같다."), SameEntries(OtherInventory->GetStash().GetEntries(), Inventory->GetStash().GetEntries()));
	TestEqual(TEXT("무기의 장전 탄이 같다."), EquippedAmmo(*OtherInventory, 0), 5);
	TestTrue(TEXT("퀵슬롯 등록이 되살아난다."), OtherInventory->GetQuickslotItemId(1) == TAG_Test_Heal);
	TestEqual(TEXT("손에 든 칸은 없다."), OtherInventory->GetSelectedEquipmentSlot(), static_cast<int32>(INDEX_NONE));
	TestNull(TEXT("빈손이다."), Other->GetHeldItemComponent()->GetHeldItem());

	// 무기를 든 채 되살리면 손이 비고, 액터의 지금 탄이 아니라 스냅샷의 탄을 갖는다.
	if (UPDWeaponMagazineComponent* Magazine = Rifle->GetMagazineComponent())
	{
		Magazine->InitializeMagazineWithAmmo(9, FGameplayTag());
	}
	Inventory->ServerConsumeByItemId(TAG_Test_Material, 15);
	TestTrue(TEXT("자기 스냅샷으로 되살린다."), Inventory->ServerApplySnapshot(Snapshot, Error));
	TestNull(TEXT("손이 빈다."), Hand->GetHeldItem());
	TestTrue(TEXT("든 무기의 액터는 없어진다."), Rifle->IsActorBeingDestroyed());
	TestEqual(TEXT("스냅샷의 장전 탄이다."), EquippedAmmo(*Inventory, 0), 5);
	TestEqual(TEXT("쓴 재료가 돌아온다."), Inventory->CountByItemId(TAG_Test_Material), 15);

	// 잘못된 스냅샷은 거절하고 아무것도 바꾸지 않는다.
	auto ExpectRejected = [this, Inventory](const TCHAR* What, const FPDPersonalItemSnapshot& Bad)
	{
		const int32 RevisionBefore = Inventory->GetRevision();
		FString BadError;
		TestFalse(What, Inventory->ServerApplySnapshot(Bad, BadError));
		TestFalse(TEXT("거절 이유가 있다."), BadError.IsEmpty());
		TestEqual(TEXT("거절하면 그대로다."), Inventory->GetRevision(), RevisionBefore);
	};

	FPDPersonalItemSnapshot WrongVersion = Snapshot;
	WrongVersion.Version = FPDPersonalItemSnapshot::CurrentVersion + 1;
	ExpectRejected(TEXT("모르는 버전은 거절한다."), WrongVersion);

	FPDPersonalItemSnapshot Unknown = Snapshot;
	Unknown.Stash[0].Item.ItemId = TAG_Test_Unknown;
	ExpectRejected(TEXT("모르는 아이템은 거절한다."), Unknown);

	FPDPersonalItemSnapshot Duplicated = Snapshot;
	FPDItemContainerEntry Copy = Snapshot.Inventory[0];
	Copy.SlotIndex = 150;
	Duplicated.Stash.Add(Copy);
	ExpectRejected(TEXT("인벤토리와 창고에 같은 아이템이 있으면 거절한다."), Duplicated);

	FPDPersonalItemSnapshot NotWeapon = Snapshot;
	NotWeapon.Equipment[0].Item = MakeInstance(TAG_Test_Material, 1);
	ExpectRejected(TEXT("장착칸의 무기 외 아이템은 거절한다."), NotWeapon);

	FPDPersonalItemSnapshot WrongQuickslot = Snapshot;
	WrongQuickslot.Quickslots[0] = TAG_Test_Material;
	ExpectRejected(TEXT("등록할 수 없는 종류의 퀵슬롯은 거절한다."), WrongQuickslot);

	FPDPersonalItemSnapshot OutOfRange = Snapshot;
	OutOfRange.Stash[0].SlotIndex = 200;
	ExpectRejected(TEXT("창고 칸 범위 밖은 거절한다."), OutOfRange);

	// 인벤토리에 없는 종류의 등록은 되살리면 풀린다. 등록은 인벤토리 보유량 기준이다.
	FPDPersonalItemSnapshot HealOnlyInStash = Snapshot;
	HealOnlyInStash.Inventory.RemoveAll([](const FPDItemContainerEntry& Entry) { return Entry.Item.ItemId == TAG_Test_Heal; });
	TestTrue(TEXT("회복품이 창고에만 있는 스냅샷을 되살린다."), Inventory->ServerApplySnapshot(HealOnlyInStash, Error));
	TestFalse(TEXT("인벤토리에 없으니 등록이 풀린다."), Inventory->GetQuickslotItemId(1).IsValid());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidReturnWeaponTest, "PADO.Core.Raid.ReturnWeapon",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRaidReturnWeaponTest::RunTest(const FString&)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	const FQuickslotItemSet Items = MakeQuickslotItemSet();
	UPDInventoryComponent* RaidInventory = nullptr;
	UPDInventoryComponent* StationInventory = nullptr;
	auto* RaidBody = SpawnPicker(World, Items.World.Catalog, RaidInventory);
	auto* StationBody = SpawnPicker(World, Items.World.Catalog, StationInventory);
	if (!TestNotNull(TEXT("Raid pawn"), RaidBody) || !TestNotNull(TEXT("Station pawn"), StationBody)) return false;
	auto* RaidPlayer = RaidBody->GetPlayerState<APDPlayerState>();
	auto* StationPlayer = StationBody->GetPlayerState<APDPlayerState>();
	const auto* StationHand = StationBody->GetHeldItemComponent();

	FPDPersonalItemSnapshot Loadout;
	const auto Primary = MakeInstance(Items.World.Rifle->ItemId, 1, 2);
	const auto Secondary = MakeInstance(Items.World.Rifle->ItemId, 1, 5);
	Loadout.Equipment = { {0, Primary}, {1, Secondary} };
	FString Error;
	if (!TestTrue(TEXT("Equip both weapon slots"), RaidInventory->ServerApplySnapshot(Loadout, Error))) return false;
	if (!TestTrue(TEXT("Draw the secondary in the raid"), RaidInventory->ServerSelectEquipmentSlot(1))) return false;
	RaidPlayer->RememberRaidReturnWeapon();
	const FPDPersonalItemSnapshot Extracted = RaidInventory->MakeSnapshot();
	TestTrue(TEXT("Extraction puts away the old pawn's weapon"), RaidInventory->ServerApplySnapshot(Extracted, Error));
	TestNull(TEXT("Old pawn has an empty hand before spectating"), RaidBody->GetHeldItemComponent()->GetHeldItem());
	RaidPlayer->SeamlessTravelTo(StationPlayer);
	if (!TestTrue(TEXT("Restore extracted loadout for the new pawn"), StationInventory->ServerApplySnapshot(Extracted, Error, true))) return false;
	StationPlayer->RestoreRaidReturnWeapon();
	const auto* Held = StationHand->GetHeldItem();
	TestTrue(TEXT("New pawn holds the same secondary and ammo"), Held && Held->GetItemInstance() == Secondary);
	TestEqual(TEXT("Both weapons remain in their original slots"), StationInventory->GetEquipment().GetUsedSlotCount(), 2);
	TestTrue(TEXT("Switch to the primary after returning"), StationInventory->ServerSelectEquipmentSlot(0));
	StationPlayer->RestoreRaidReturnWeapon();
	TestEqual(TEXT("The travel selection is consumed"), StationInventory->GetSelectedEquipmentSlot(), 0);

	RaidPlayer->RememberRaidReturnWeapon();
	RaidPlayer->SeamlessTravelTo(StationPlayer);
	if (!TestTrue(TEXT("Restore the holstered loadout"), StationInventory->ServerApplySnapshot(Extracted, Error, true))) return false;
	StationPlayer->RestoreRaidReturnWeapon();
	Held = StationHand->GetHeldItem();
	TestTrue(TEXT("A holstered loadout returns with the first equipped weapon in hand"), Held && Held->GetItemInstance() == Primary);

	RaidPlayer->SeamlessTravelTo(StationPlayer);
	if (!TestTrue(TEXT("Restore a loadout without the remembered weapon"), StationInventory->ServerApplySnapshot(FPDPersonalItemSnapshot(), Error, true))) return false;
	StationPlayer->RestoreRaidReturnWeapon();
	TestNull(TEXT("A remembered weapon cannot draw without a matching restored item"), StationHand->GetHeldItem());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryQuickslotThrowTest,
	"PADO.Inventory.Quickslot.ThrowConsumesOne",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryQuickslotThrowTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	FQuickslotItemSet Items = MakeHealItemSet();

	// 수류탄과 같은 사용 행동이다. 총처럼 조준 중에만 실행 순간 1개를 쓰고 던진다. 몽타주가 없어 누르는 즉시 실행한다.
	UPDSingleActionDefinition* ThrowAction = NewObject<UPDSingleActionDefinition>(Items.Bandage);
	ThrowAction->ActionTargeting = NewObject<UPDSelfTargeting>(ThrowAction);
	ThrowAction->bRequireAim = true;
	UPDThrowProjectileFragment* Throw = NewObject<UPDThrowProjectileFragment>(ThrowAction);
	Throw->LaunchConfig.ProjectileMesh = NewObject<UStaticMesh>(ThrowAction);
	Throw->ExplosionConfig.FuseDuration = 3.0f;
	FPDActionHookStruct& Execute = ThrowAction->ActionHooks.AddDefaulted_GetRef();
	Execute.HookTag = TAG_PD_ActionHook_OnExecute;
	Execute.Fragments.Add(NewObject<UPDConsumeInventoryItemFragment>(ThrowAction));
	Execute.Fragments.Add(Throw);
	Items.Bandage->UseAction = ThrowAction;

	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	UPDAbilitySystemComponent* AbilitySystem = AbilitySystemOf(Body);
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("ASC가 있다."), AbilitySystem))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	const auto CountProjectiles = [World]()
	{
		int32 Count = 0;
		for (TActorIterator<APDActionProjectile> It(World); It; ++It) Count += IsValid(*It) ? 1 : 0;
		return Count;
	};

	Inventory->ServerCreateItem(TAG_Test_Heal, 1);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 0));
	Inventory->ServerCreateItem(TAG_Test_Bandage, 2);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Bandage, 1));

	// 회복품의 우클릭은 동료에게 쓰기라 조준하지 않는다.
	TestTrue(TEXT("3번으로 회복품을 든다."), Inventory->ServerSelectQuickslot(0));
	Body->StartShouldering();
	TestTrue(TEXT("회복품을 들면 우클릭 조준이 되지 않는다."), Body->GetAimState() == EPDAimState::Idle);
	Body->StopShouldering();

	TestTrue(TEXT("4번으로 투척물을 든다."), Inventory->ServerSelectQuickslot(1));
	TestEqual(TEXT("들기만 하면 쓰지 않는다."), Inventory->CountByItemId(TAG_Test_Bandage), 2);
	PressUse(*Hand);
	TestEqual(TEXT("조준하지 않으면 던지지 않는다."), Inventory->CountByItemId(TAG_Test_Bandage), 2);
	TestEqual(TEXT("조준하지 않으면 투사체가 없다."), CountProjectiles(), 0);

	Body->StartShouldering();
	TestTrue(TEXT("투척물은 총처럼 견착한다."), Body->GetAimState() == EPDAimState::Shouldered);
	TestTrue(TEXT("견착 중 좌클릭으로 던진다."), PressUse(*Hand));
	TestEqual(TEXT("던질 때 1개를 쓴다."), Inventory->CountByItemId(TAG_Test_Bandage), 1);
	TestEqual(TEXT("투사체 하나가 날아간다."), CountProjectiles(), 1);
	TestFalse(TEXT("실행했으면 준비 상태가 남지 않는다."), AbilitySystem->HasMatchingGameplayTag(TAG_PD_State_Action_Preparing));
	TestFalse(TEXT("행동이 끝나면 조준 유지도 풀린다."), AbilitySystem->HasMatchingGameplayTag(TAG_PD_State_Action_AimHeld));

	// 투척이 조준을 붙잡는 동안은 우클릭을 떼도 견착이 유지되고, 끝나면 그때의 입력을 따른다.
	UTPSCharacterMovementComponent* Movement = Body->GetTPSMovement();
	AActor* BodyActor = Body;
	AbilitySystem->AddLooseGameplayTag(TAG_PD_State_Action_AimHeld);
	BodyActor->Tick(0.0f);
	Body->StopShouldering();
	TestTrue(TEXT("붙잡는 동안 우클릭을 떼도 견착이다."), Body->GetAimState() == EPDAimState::Shouldered);
	TestTrue(TEXT("몸은 계속 조준 방향을 본다."), Movement->IsAimingRequested());
	AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_Action_AimHeld);
	BodyActor->Tick(0.0f);
	TestTrue(TEXT("끝나면 뗀 입력대로 조준이 풀린다."), Body->GetAimState() == EPDAimState::Idle);
	TestFalse(TEXT("몸도 이동 방향으로 돌아간다."), Movement->IsAimingRequested());

	Body->StartShouldering();
	AbilitySystem->AddLooseGameplayTag(TAG_PD_State_Action_AimHeld);
	BodyActor->Tick(0.0f);
	AbilitySystem->RemoveLooseGameplayTag(TAG_PD_State_Action_AimHeld);
	BodyActor->Tick(0.0f);
	TestTrue(TEXT("끝날 때도 누르고 있으면 견착이 그대로다."), Body->GetAimState() == EPDAimState::Shouldered);
	TestTrue(TEXT("몸도 조준 방향을 유지한다."), Movement->IsAimingRequested());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInventoryQuickslotHealResearchTest,
	"PADO.Inventory.Quickslot.HealResearch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInventoryQuickslotHealResearchTest::RunTest(const FString& Parameters)
{
	using namespace PDInventoryTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FQuickslotItemSet Items = MakeHealItemSet();
	UPDTimedActionDefinition* UseAction = Cast<UPDTimedActionDefinition>(Items.Heal->UseAction);
	UPDInventoryComponent* Inventory = nullptr;
	ATPSCharacterBase* Body = World ? SpawnPicker(World, Items.World.Catalog, Inventory) : nullptr;
	UPDAbilitySystemComponent* AbilitySystem = AbilitySystemOf(Body);
	if (!TestNotNull(TEXT("인벤토리를 가진 몸을 만든다."), Body) ||
		!TestNotNull(TEXT("ASC가 있다."), AbilitySystem) ||
		!TestNotNull(TEXT("회복품은 시간 행동이다."), UseAction))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDHeldItemComponent* Hand = Body->GetHeldItemComponent();
	StandStill(Body);

	// 실제 회복품(DA_Item_Heal)처럼 회복품 분류만 단다. 연구 5단계(-0.5초)·회복량 2단계(+6)다.
	const FGameplayTag HealCategory = FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Heal"));
	Items.Heal->ItemTags.AddTag(HealCategory);
	TestEqual(TEXT("연구가 없으면 정의의 시간이다."),
		UPDUserValueRules::Resolve(TAG_PD_Value_UseTime, HealDuration, Items.Heal, AbilitySystem), HealDuration, 0.001f);
	AbilitySystem->SetNumericAttributeBase(UPDCombatAttributeSet::GetHealTimeReductionAttribute(), 0.5f);
	AbilitySystem->SetNumericAttributeBase(UPDCombatAttributeSet::GetHealAmountBonusAttribute(), 6.0f);

	Inventory->ServerCreateItem(TAG_Test_Heal, 3);
	Inventory->ServerExecuteCommand(MakeRegister(*Inventory, TAG_Test_Heal, 0));
	TestTrue(TEXT("3번으로 회복품을 든다."), Inventory->ServerSelectQuickslot(0));
	Damage(Body, 50.0f);
	TestTrue(TEXT("좌클릭으로 시작한다."), PressUse(*Hand));
	float Remaining = 0.0f;
	float Duration = 0.0f;
	TestTrue(TEXT("진행 상태를 읽는다."), AbilitySystem->GetTimedActionProgress(Remaining, Duration));
	TestEqual(TEXT("진행 시간은 연구만큼 짧다."), Duration, HealDuration - 0.5f, 0.01f);
	PDTestWorldUtils::AdvanceTimers(*World, 2.4f);
	TestEqual(TEXT("줄어든 시간 전에는 회복하지 않는다."), HealthOf(Body), 50.0f, 0.01f);
	PDTestWorldUtils::AdvanceTimers(*World, 0.2f);
	TestEqual(TEXT("줄어든 시간에 끝나고 연구 회복량을 더한다."), HealthOf(Body), 96.0f, 0.01f);
	TestEqual(TEXT("완료하면 1개를 쓴다."), Inventory->CountByItemId(TAG_Test_Heal), 2);

	AbilitySystem->SetNumericAttributeBase(UPDCombatAttributeSet::GetHealTimeReductionAttribute(), 10.0f);
	TestEqual(TEXT("아무리 줄어도 규칙 에셋 하한 0.05초다."),
		UPDUserValueRules::Resolve(TAG_PD_Value_UseTime, HealDuration, Items.Heal, AbilitySystem), 0.05f, 0.001f);
	Items.Heal->ItemTags.RemoveTag(HealCategory);
	TestEqual(TEXT("회복품 분류가 없으면 줄이지 않는다."),
		UPDUserValueRules::Resolve(TAG_PD_Value_UseTime, HealDuration, Items.Heal, AbilitySystem), HealDuration, 0.001f);

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
