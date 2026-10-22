#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include <limits>
#include "NativeGameplayTags.h"
#include "Engine/DataTable.h"
#include "Perception/AISense_Hearing.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceResearchData.h"
#include "NPC/Service/Struct/PDServiceResearchLevel.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AbilitySystem/Effect/PDGE_ResearchStats.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Fragment/PDRestoreHealthFragment.h"
#include "PADO/Character/PDPlayerController.h"
#include "PADO/Character/PDPlayerState.h"
#include "PADO/Character/PDResearchComponent.h"
#include "PADO/Character/PDRunNoiseComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Trait/PDItemContainerTrait.h"
#include "PADO/Item/Trait/PDItemEquipmentTrait.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"

namespace PDNoiseTests
{
	TArray<FAINoiseEvent>* GetNoiseEvents(UWorld& World);
}

/** 서비스의 연구 단계를 바꾸고 실제 구입·복원처럼 변경 알림을 보낸다. */
struct FPDResearchTestAccess
{
	static void SetLevels(UPDServiceComponent& Service, const TArray<FPDServiceResearchLevel>& Levels)
	{
		Service.RuntimeState.ResearchLevels = Levels;
		Service.OnRuntimeChanged.Broadcast();
	}
};

namespace PDResearchTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BagId, "Item.Id.Test.Research.Backpack");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(VestId, "Item.Id.Test.Research.Vest");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(CargoId, "Item.Id.Test.Research.Cargo");

	const FName MaxHealth(TEXT("Research_MaxHealth"));
	const FName HealAmount(TEXT("Research_HealAmount"));
	const FName HealTime(TEXT("Research_HealTime"));
	const FName GunDamage(TEXT("Research_GunDamage"));
	const FName ReloadTime(TEXT("Research_ReloadTime"));
	const FName InventorySlots(TEXT("Research_InventorySlots"));
	const FName CarryWeight(TEXT("Research_CarryWeight"));
	const FName RunNoise(TEXT("Research_RunNoise"));

	FPDServiceResearchLevel Level(FName ResearchId, int32 Value)
	{
		FPDServiceResearchLevel Entry;
		Entry.ResearchId = ResearchId;
		Entry.Level = Value;
		return Entry;
	}

	/** 서비스가 읽는 연구 표(Research.csv)의 그 단계 값이다. 행이 없으면 NaN이라 비교가 실패한다. */
	float TableValue(FName ResearchId, int32 Value)
	{
		const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/PADO/NPC/DT_ServiceResearch.DT_ServiceResearch"));
		const FPDServiceResearchData* Row = Table ? Table->FindRow<FPDServiceResearchData>(ResearchId, TEXT("Test"), false) : nullptr;
		return Row && Row->Values.IsValidIndex(Value - 1) ? Row->Values[Value - 1] : std::numeric_limits<float>::quiet_NaN();
	}

	float Attribute(const UAbilitySystemComponent& AbilitySystem, const FGameplayAttribute& Attribute)
	{
		return static_cast<float>(AbilitySystem.GetNumericAttribute(Attribute));
	}

	/** 컨트롤러(NPC 서비스)가 있는 플레이어다. 연구 컴포넌트는 BeginPlay에서 그 서비스를 구독한다. */
	struct FPlayer
	{
		ATPSCharacterBase* Body = nullptr;
		APDPlayerState* PlayerState = nullptr;
		UAbilitySystemComponent* AbilitySystem = nullptr;
		UPDInventoryComponent* Inventory = nullptr;
		UPDServiceComponent* Service = nullptr;
		UPDResearchComponent* Research = nullptr;

		FPlayer(UWorld* World, const FVector& Location = FVector::ZeroVector)
		{
			APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
			Body = Controller ? PDCharacterTestUtils::SpawnPlayerCharacter(World, Location) : nullptr;
			PlayerState = Body ? Body->GetPlayerState<APDPlayerState>() : nullptr;
			if (!PlayerState)
			{
				return;
			}
			PlayerState->SetOwner(Controller);
			Controller->PlayerState = PlayerState;
			Controller->Possess(Body);
			PlayerState->DispatchBeginPlay();
			AbilitySystem = PlayerState->GetAbilitySystemComponent();
			Inventory = PlayerState->GetInventoryComponent();
			Service = Controller->FindComponentByClass<UPDServiceComponent>();
			Research = PlayerState->GetResearchComponent();
		}
		bool IsValid() const { return Body && PlayerState && AbilitySystem && Inventory && Service && Research; }
		void SetLevels(const TArray<FPDServiceResearchLevel>& Levels) const { FPDResearchTestAccess::SetLevels(*Service, Levels); }
	};

	UPDItemDefinition* Definition(FGameplayTag Id, EPDEquipmentType Type, int32 Slots, float Weight)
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
			UPDItemContainerTrait* Container = NewObject<UPDItemContainerTrait>(Def);
			Container->SlotCapacity = Slots;
			Container->AdditionalMaxWeight = Weight;
			Def->Traits.Add(Container);
		}
		return Def;
	}

	UPDItemCatalog* MakeCatalog()
	{
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		FString Error;
		check(Catalog->Initialize({
			Definition(BagId, EPDEquipmentType::Backpack, 4, 10.0f),
			Definition(VestId, EPDEquipmentType::BodyArmor, 2, 5.0f),
			Definition(CargoId, EPDEquipmentType::None, 0, 0.0f) }, Error));
		return Catalog;
	}

	EPDInventoryCommandStatus Equip(UPDInventoryComponent& Inventory, FGameplayTag Id, int32 To)
	{
		FPDItemInstance Item = FPDItemInstance::MakeNew(Id, 1);
		if (Inventory.ServerAddItem(Item) != EPDItemContainerResult::Success) return EPDInventoryCommandStatus::Rejected;
		int32 From = INDEX_NONE;
		Inventory.GetContainer().FindByInstanceId(Item.InstanceId, &From);
		FPDInventoryCommand Command;
		Command.Type = EPDInventoryCommandType::Equip;
		Command.SourceSlot = From;
		Command.ExpectedSourceId = Item.InstanceId;
		Command.ExpectedSourceQuantity = 1;
		Command.TargetSlot = To;
		return Inventory.ServerExecuteCommand(Command).Status;
	}

	FGuid IdAt(const UPDInventoryComponent& Inventory, int32 Slot)
	{
		const FPDItemInstance* Item = Inventory.GetContainer().FindBySlot(Slot);
		return Item ? Item->InstanceId : FGuid();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDResearchEffectsTest, "PADO.Research.Effects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDResearchEffectsTest::RunTest(const FString&)
{
	using namespace PDResearchTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FPlayer P(World);
	if (!TestTrue(TEXT("연구를 받을 플레이어를 만든다."), P.IsValid()))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UAbilitySystemComponent& ASC = *P.AbilitySystem;
	const float BaseMaxHealth = Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute());
	const auto EffectCount = [&ASC]() { return ASC.GetGameplayEffectCount(UPDGE_ResearchStats::StaticClass(), nullptr); };
	TestEqual(TEXT("구독하면 연구 효과를 건다"), EffectCount(), 1);
	UPDGE_Damage::ApplyDamage(ASC, ASC, 40.0f, nullptr);
	const float Health = Attribute(ASC, UPDHealthAttributeSet::GetHealthAttribute());

	// 서비스의 단계가 바뀌면(연구 구입·복원) 알림으로 효과가 바뀐다. 누가 따로 부르지 않는다.
	P.SetLevels({ Level(MaxHealth, 1), Level(HealAmount, 2), Level(HealTime, 3),
		Level(GunDamage, 4), Level(ReloadTime, 5), Level(RunNoise, 5) });
	TestEqual(TEXT("최대 체력 1단계"), Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute()), BaseMaxHealth + TableValue(MaxHealth, 1), 0.001f);
	TestEqual(TEXT("회복량 2단계"), Attribute(ASC, UPDCombatAttributeSet::GetHealAmountBonusAttribute()), TableValue(HealAmount, 2), 0.001f);
	TestEqual(TEXT("회복 시간 3단계는 줄이는 초다"), Attribute(ASC, UPDCombatAttributeSet::GetHealTimeReductionAttribute()), -TableValue(HealTime, 3), 0.001f);
	TestEqual(TEXT("총기 피해 4단계는 비율이다"), Attribute(ASC, UPDCombatAttributeSet::GetGunDamageBonusAttribute()), TableValue(GunDamage, 4), 0.001f);
	TestEqual(TEXT("재장전 5단계는 줄이는 초다"), Attribute(ASC, UPDCombatAttributeSet::GetReloadTimeReductionAttribute()), -TableValue(ReloadTime, 5), 0.001f);
	TestEqual(TEXT("달리기 소리 5단계는 줄이는 cm다"), Attribute(ASC, UPDCombatAttributeSet::GetRunNoiseRadiusReductionAttribute()), -100.0f * TableValue(RunNoise, 5), 0.01f);
	TestEqual(TEXT("최대 체력이 늘어도 현재 체력은 그대로다"), Attribute(ASC, UPDHealthAttributeSet::GetHealthAttribute()), Health, 0.001f);
	TestEqual(TEXT("단계는 서비스에서 읽는다"), P.Research->GetResearchLevel(ReloadTime), 5);
	TestEqual(TEXT("받지 않은 연구는 0단계다"), P.Research->GetResearchLevel(InventorySlots), 0);
	TestEqual(TEXT("걸린 효과의 값만 바꾼다"), EffectCount(), 1);

	// Value1~5는 그 단계까지의 누적이다. 2단계는 1단계 값에 더하지 않고 바꾼다.
	P.SetLevels({ Level(MaxHealth, 2) });
	TestEqual(TEXT("2단계는 1단계를 바꾼다"), Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute()), BaseMaxHealth + TableValue(MaxHealth, 2), 0.001f);
	TestEqual(TEXT("목록에서 빠진 연구는 0이 된다"), Attribute(ASC, UPDCombatAttributeSet::GetHealAmountBonusAttribute()), 0.0f, 0.001f);
	P.SetLevels({ Level(MaxHealth, 2) });
	TestEqual(TEXT("같은 단계를 다시 받아도 쌓이지 않는다"), Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute()), BaseMaxHealth + TableValue(MaxHealth, 2), 0.001f);
	P.SetLevels({ Level(MaxHealth, 9) });
	TestEqual(TEXT("표보다 높은 단계는 마지막 값이다"), Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute()), BaseMaxHealth + TableValue(MaxHealth, 5), 0.001f);
	TestEqual(TEXT("단계가 바뀌어도 효과는 하나다"), EffectCount(), 1);

	// 리스폰은 모든 효과를 지우지만 연구는 다시 걸린다.
	P.SetLevels({ Level(MaxHealth, 3), Level(GunDamage, 1) });
	P.PlayerState->ResetForRespawn();
	const float ResearchedMaxHealth = BaseMaxHealth + TableValue(MaxHealth, 3);
	TestEqual(TEXT("리스폰 뒤에도 최대 체력 연구가 남는다"), Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute()), ResearchedMaxHealth, 0.001f);
	TestEqual(TEXT("리스폰 뒤에도 총기 피해 연구가 남는다"), Attribute(ASC, UPDCombatAttributeSet::GetGunDamageBonusAttribute()), TableValue(GunDamage, 1), 0.001f);
	TestEqual(TEXT("리스폰 체력은 연구된 최대 체력이다"), Attribute(ASC, UPDHealthAttributeSet::GetHealthAttribute()), ResearchedMaxHealth, 0.001f);
	TestEqual(TEXT("리스폰 뒤에도 연구 효과는 하나다"), EffectCount(), 1);

	P.SetLevels({});
	TestEqual(TEXT("연구가 없으면 기본 최대 체력이다"), Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute()), BaseMaxHealth, 0.001f);
	TestEqual(TEXT("줄어든 최대 체력을 넘지 않는다"), Attribute(ASC, UPDHealthAttributeSet::GetHealthAttribute()), BaseMaxHealth, 0.001f);

	// 컨트롤러가 없는 플레이어는 단계 0으로 본다.
	ATPSCharacterBase* Lone = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(500, 0, 0));
	APDPlayerState* LoneState = Lone ? Lone->GetPlayerState<APDPlayerState>() : nullptr;
	if (TestNotNull(TEXT("컨트롤러 없는 플레이어"), LoneState))
	{
		LoneState->DispatchBeginPlay();
		TestEqual(TEXT("서비스가 없으면 0단계다"), LoneState->GetResearchComponent()->GetResearchLevel(MaxHealth), 0);
		TestEqual(TEXT("서비스가 없으면 연구 효과를 걸지 않는다"),
			LoneState->GetAbilitySystemComponent()->GetGameplayEffectCount(UPDGE_ResearchStats::StaticClass(), nullptr), 0);

		// BeginPlay 뒤에 컨트롤러가 붙어도 그 서비스를 구독한다.
		APDPlayerController* LateController = World->SpawnActor<APDPlayerController>();
		UPDServiceComponent* LateService = LateController ? LateController->FindComponentByClass<UPDServiceComponent>() : nullptr;
		if (TestNotNull(TEXT("나중에 붙는 컨트롤러의 서비스"), LateService))
		{
			LoneState->SetOwner(LateController);
			FPDResearchTestAccess::SetLevels(*LateService, { Level(MaxHealth, 1) });
			TestEqual(TEXT("나중에 붙은 컨트롤러의 연구 단계를 반영한다"),
				Attribute(*LoneState->GetAbilitySystemComponent(), UPDHealthAttributeSet::GetMaxHealthAttribute()),
				BaseMaxHealth + TableValue(MaxHealth, 1), 0.001f);
		}
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDResearchSpawnOrderTest, "PADO.Research.SpawnOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDResearchSpawnOrderTest::RunTest(const FString&)
{
	using namespace PDResearchTests;
	// 실제 게임 순서다. 컨트롤러가 먼저 있고, PlayerState는 그 컨트롤러를 주인으로 생성되며(ASC 초기화 전에
	// 주인이 정해진다), 몸은 나중에 붙는다.
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
	UPDServiceComponent* Service = Controller ? Controller->FindComponentByClass<UPDServiceComponent>() : nullptr;
	if (!TestNotNull(TEXT("컨트롤러의 서비스"), Service))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	FPDResearchTestAccess::SetLevels(*Service, { Level(MaxHealth, 2) });
	FActorSpawnParameters Params;
	Params.Owner = Controller;
	APDPlayerState* PlayerState = World->SpawnActor<APDPlayerState>(Params);
	if (!TestNotNull(TEXT("주인을 정한 채 PlayerState를 만든다(여기서 죽으면 안 된다)"), PlayerState))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Controller->PlayerState = PlayerState;
	PlayerState->DispatchBeginPlay();
	ATPSCharacterBase* Body = World->SpawnActor<ATPSCharacterBase>();
	if (TestNotNull(TEXT("몸"), Body))
	{
		Body->SetPlayerState(PlayerState);
		Body->InitializeAbilitySystem(PlayerState->GetPDAbilitySystemComponent(), PlayerState);
		UAbilitySystemComponent& ASC = *PlayerState->GetAbilitySystemComponent();
		const float Expected = 100.0f + TableValue(MaxHealth, 2);
		TestEqual(TEXT("몸이 연결되면 생성 전에 정해진 연구가 걸린다"), Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute()), Expected, 0.001f);
		TestEqual(TEXT("연구 효과는 하나다"), ASC.GetGameplayEffectCount(UPDGE_ResearchStats::StaticClass(), nullptr), 1);
		FPDResearchTestAccess::SetLevels(*Service, { Level(MaxHealth, 3) });
		TestEqual(TEXT("그 뒤의 단계 변경도 반영한다"), Attribute(ASC, UPDHealthAttributeSet::GetMaxHealthAttribute()), 100.0f + TableValue(MaxHealth, 3), 0.001f);
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDResearchInventoryTest, "PADO.Research.InventoryCapacity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDResearchInventoryTest::RunTest(const FString&)
{
	using namespace PDResearchTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	UPDItemCatalog* Catalog = MakeCatalog();
	const FPlayer P(World);
	if (!TestTrue(TEXT("연구를 받을 플레이어를 만든다."), P.IsValid()))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDInventoryComponent& Inventory = *P.Inventory;
	Inventory.SetCatalogOverride(Catalog);
	const int32 BaseSlots = Inventory.GetBaseSlotCapacity();
	const float BaseWeight = Inventory.GetMaxWeight();
	const int32 Slots1 = FMath::RoundToInt(TableValue(InventorySlots, 1));
	const int32 Slots2 = FMath::RoundToInt(TableValue(InventorySlots, 2));

	// 연구 칸은 기본 칸에 붙는다. 그 뒤에 배낭 칸, 조끼 칸이 온다.
	P.SetLevels({ Level(InventorySlots, 1), Level(CarryWeight, 2) });
	TestEqual(TEXT("기본 칸이 늘어난다"), Inventory.GetBaseSlotCapacity(), BaseSlots + Slots1);
	TestEqual(TEXT("휴대 무게가 늘어난다"), Inventory.GetMaxWeight(), BaseWeight + TableValue(CarryWeight, 2), 0.001f);
	TestEqual(TEXT("배낭을 멘다"), Equip(Inventory, BagId, UPDInventoryComponent::BackpackSlot), EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("조끼를 입는다"), Equip(Inventory, VestId, UPDInventoryComponent::BodyArmorSlot), EPDInventoryCommandStatus::Applied);
	TestEqual(TEXT("장비를 바꿔도 연구 칸이 남는다"), Inventory.GetBaseSlotCapacity(), BaseSlots + Slots1);
	TestEqual(TEXT("배낭 칸은 연구 칸 뒤다"), Inventory.FindStorageEquipmentSlot(BaseSlots + Slots1), UPDInventoryComponent::BackpackSlot);
	TestEqual(TEXT("무게는 연구와 장비를 더한다"), Inventory.GetMaxWeight(), BaseWeight + TableValue(CarryWeight, 2) + 15.0f, 0.001f);
	for (int32 Index = 0; Index < Inventory.GetSlotCapacity(); ++Index)
	{
		Inventory.ServerAddItem(FPDItemInstance::MakeNew(CargoId, 1));
	}
	const int32 OldBag = BaseSlots + Slots1;
	const int32 OldVest = OldBag + 4;
	const FGuid BagFirst = IdAt(Inventory, OldBag);
	const FGuid VestLast = IdAt(Inventory, OldVest + 1);
	TestTrue(TEXT("모든 칸이 찬다"), BagFirst.IsValid() && VestLast.IsValid());

	// 단계가 오르면 배낭·조끼 물품은 자기 구역의 같은 자리를 지킨 채 뒤로 밀린다.
	P.SetLevels({ Level(InventorySlots, 2), Level(CarryWeight, 2) });
	const int32 NewBag = BaseSlots + Slots2;
	TestEqual(TEXT("2단계 기본 칸"), Inventory.GetBaseSlotCapacity(), NewBag);
	TestEqual(TEXT("배낭 첫 물품은 배낭 첫 칸에 있다"), IdAt(Inventory, NewBag), BagFirst);
	TestEqual(TEXT("조끼 끝 물품은 조끼 끝 칸에 있다"), IdAt(Inventory, NewBag + 5), VestLast);
	TestFalse(TEXT("새 연구 칸은 비어 있다"), IdAt(Inventory, OldBag).IsValid());

	// 출처가 다른 보너스는 더해지고, 연구가 바뀌어도 서로 덮어쓰지 않는다.
	TestTrue(TEXT("다른 출처 보너스를 더한다"), Inventory.ServerSetBaseCapacityBonus(TEXT("Test"), 1, 0.0f));
	TestEqual(TEXT("두 출처의 합이다"), Inventory.GetBaseSlotCapacity(), NewBag + 1);
	P.SetLevels({ Level(InventorySlots, 2), Level(CarryWeight, 3) });
	TestEqual(TEXT("연구가 바뀌어도 다른 출처는 남는다"), Inventory.GetBaseSlotCapacity(), NewBag + 1);
	TestTrue(TEXT("0이면 그 출처를 지운다"), Inventory.ServerSetBaseCapacityBonus(TEXT("Test"), 0, 0.0f));
	TestEqual(TEXT("연구 칸만 남는다"), Inventory.GetBaseSlotCapacity(), NewBag);
	P.SetLevels({ Level(InventorySlots, 2), Level(CarryWeight, 2) });

	// 저장을 되살릴 때는 서비스 복원이 먼저 끝나야 연구 칸·뒤 칸 물품이 돌아온다.
	const FPDPersonalItemSnapshot Snapshot = Inventory.MakeSnapshot();
	FString Error;
	const FPlayer Plain(World, FVector(500, 0, 0));
	const FPlayer Researched(World, FVector(-500, 0, 0));
	if (TestTrue(TEXT("되살릴 플레이어를 만든다."), Plain.IsValid() && Researched.IsValid()))
	{
		Plain.Inventory->SetCatalogOverride(Catalog);
		TestFalse(TEXT("연구 없이 되살리면 칸이 모자라 거부한다"), Plain.Inventory->ServerApplySnapshot(Snapshot, Error));
		Researched.Inventory->SetCatalogOverride(Catalog);
		Researched.SetLevels({ Level(InventorySlots, 2), Level(CarryWeight, 2) });
		TestTrue(TEXT("서비스 단계가 먼저 들어오면 되살린다"), Researched.Inventory->ServerApplySnapshot(Snapshot, Error));
		TestEqual(TEXT("배낭 물품이 같은 칸으로 돌아온다"), IdAt(*Researched.Inventory, NewBag), BagFirst);
		TestEqual(TEXT("조끼 물품이 같은 칸으로 돌아온다"), IdAt(*Researched.Inventory, NewBag + 5), VestLast);
	}

	// 줄어서 물품이 칸 밖으로 밀리면 바꾸지 않는다.
	Inventory.ServerAddItem(FPDItemInstance::MakeNew(CargoId, 1));
	AddExpectedMessagePlain(TEXT("변경으로 칸 밖에 놓이는 물품"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("물품이 있는 연구 칸은 없애지 않는다"), Inventory.ServerSetBaseCapacityBonus(UPDResearchComponent::CapacityBonusSource, 0, 0.0f));
	TestEqual(TEXT("칸 수가 그대로다"), Inventory.GetBaseSlotCapacity(), NewBag);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDResearchHealUserTest, "PADO.Research.HealAmountUsesUser",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDResearchHealUserTest::RunTest(const FString&)
{
	using namespace PDResearchTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	const FPlayer Medic(World);
	const FPlayer Patient(World, FVector(150, 0, 0));
	if (!TestTrue(TEXT("연구 단계가 다른 두 플레이어를 만든다."), Medic.IsValid() && Patient.IsValid()))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Medic.SetLevels({ Level(HealAmount, 2) });
	Patient.SetLevels({ Level(HealAmount, 5) });
	// 회복품은 분류 태그만 단다. 소모품 분류가 없어도(다른 분류와 독립) 회복품이면 연구가 붙는다.
	UPDItemDefinition* HealItem = NewObject<UPDItemDefinition>();
	HealItem->ItemTags.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Heal")));
	HealItem->ItemTags.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Gun")));
	UPDItemDefinition* OtherItem = NewObject<UPDItemDefinition>();
	OtherItem->ItemTags.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Gun")));
	UPDRestoreHealthFragment* Restore = NewObject<UPDRestoreHealthFragment>();
	Restore->Amount = 40.0f;
	const auto Heal = [Restore](const UObject* Item, const FPlayer& User, const FPlayer& Target)
	{
		FPDActionExecutionContext Context;
		Context.SourceActor = User.Body;
		Context.SourceAbilitySystem = User.AbilitySystem;
		Context.TargetAbilitySystem = Target.AbilitySystem;
		Context.EffectSourceObject = const_cast<UObject*>(Item);
		return Restore->Execute(Context);
	};
	const auto HealthOf = [](const FPlayer& Player) { return Attribute(*Player.AbilitySystem, UPDHealthAttributeSet::GetHealthAttribute()); };

	UPDGE_Damage::ApplyDamage(*Patient.AbilitySystem, *Patient.AbilitySystem, 60.0f, nullptr);
	float Before = HealthOf(Patient);
	TestTrue(TEXT("동료를 회복한다"), Heal(HealItem, Medic, Patient));
	TestEqual(TEXT("동료 회복량은 쓰는 사람(2단계)의 연구다"), HealthOf(Patient), Before + 40.0f + TableValue(HealAmount, 2), 0.001f);

	UPDGE_Damage::ApplyDamage(*Medic.AbilitySystem, *Medic.AbilitySystem, 60.0f, nullptr);
	Before = HealthOf(Medic);
	TestTrue(TEXT("반대로 회복한다"), Heal(HealItem, Patient, Medic));
	TestEqual(TEXT("받는 사람의 연구가 아니라 쓰는 사람(5단계)의 연구다"), HealthOf(Medic), Before + 40.0f + TableValue(HealAmount, 5), 0.001f);

	// 회복품 분류가 없는 출처(다른 아이템, 아이템이 아닌 회복)에는 회복량 연구가 붙지 않는다.
	UPDGE_Damage::ApplyDamage(*Medic.AbilitySystem, *Medic.AbilitySystem, 60.0f, nullptr);
	Before = HealthOf(Medic);
	TestTrue(TEXT("회복품이 아닌 아이템의 회복"), Heal(OtherItem, Patient, Medic));
	TestEqual(TEXT("회복품 분류가 없으면 연구가 붙지 않는다"), HealthOf(Medic), Before + 40.0f, 0.001f);
	UPDGE_Damage::ApplyDamage(*Medic.AbilitySystem, *Medic.AbilitySystem, 60.0f, nullptr);
	Before = HealthOf(Medic);
	TestTrue(TEXT("아이템이 아닌 회복"), Heal(nullptr, Patient, Medic));
	TestEqual(TEXT("아이템이 아닌 회복에도 연구가 붙지 않는다"), HealthOf(Medic), Before + 40.0f, 0.001f);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDResearchRunNoiseTest, "PADO.Research.RunNoise",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDResearchRunNoiseTest::RunTest(const FString&)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	ATPSCharacterBase* Body = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0, 0, 100)) : nullptr;
	TArray<FAINoiseEvent>* Events = World ? PDNoiseTests::GetNoiseEvents(*World) : nullptr;
	UTPSCharacterMovementComponent* Movement = Body ? Body->GetTPSMovement() : nullptr;
	UPDRunNoiseComponent* Noise = Body ? Body->GetRunNoiseComponent() : nullptr;
	UAbilitySystemComponent* AbilitySystem = Body ? Body->GetAbilitySystemComponent() : nullptr;
	if (!TestTrue(TEXT("달릴 플레이어를 만든다."), Movement && Noise && AbilitySystem) || !TestNotNull(TEXT("엔진 청각 큐가 있다."), Events))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	if (!Body->HasActorBegunPlay())
	{
		Body->DispatchBeginPlay();
	}
	// 0.5초 간격 타이머가 한 번 도는 구간이다. 정확히 0.5초면 만료 시각과 겹쳐 다음 구간으로 밀릴 수 있다.
	constexpr float NoiseStep = 0.55f;
	const auto Run = [Movement]()
	{
		Movement->SetMovementMode(MOVE_Walking);
		Movement->Velocity = FVector(Movement->RunningSpeed, 0, 0);
	};

	Run();
	TestTrue(TEXT("기본 달리기는 소리를 낸다"), Noise->IsMakingNoise());
	TestEqual(TEXT("기본 반경은 3m다"), Noise->GetRadius(), 300.0f, 0.01f);
	Events->Reset();
	PDTestWorldUtils::AdvanceTimers(*World, NoiseStep);
	if (TestEqual(TEXT("달리는 동안 0.5초마다 한 번 알린다"), Events->Num(), 1))
	{
		const FAINoiseEvent& Event = Events->Last();
		TestEqual(TEXT("달리기 소리 이름이다"), Event.Tag, UPDRunNoiseComponent::NoiseTag);
		TestEqual(TEXT("반경이 들어간다"), Event.MaxRange, 300.0f, 0.01f);
		TestTrue(TEXT("발생자는 달린 사람이다"), Event.Instigator == Body);
		TestTrue(TEXT("달린 사람 위치에서 난다"), Event.NoiseLocation.Equals(Body->GetActorLocation()));
	}

	Movement->Velocity = FVector(Movement->SprintingSpeed, 0, 0);
	TestTrue(TEXT("전력 질주도 소리를 낸다"), Noise->IsMakingNoise());
	Movement->Velocity = FVector(Movement->WalkingSpeed, 0, 0);
	TestFalse(TEXT("걷기 속도 이하면 내지 않는다"), Noise->IsMakingNoise());
	Run();
	Movement->SetWantsToWalk(true);
	TestFalse(TEXT("걷기 입력 중에는 내지 않는다"), Noise->IsMakingNoise());
	Movement->SetWantsToWalk(false);
	Movement->SetWantsToAim(true);
	TestFalse(TEXT("조준 이동은 내지 않는다"), Noise->IsMakingNoise());
	Movement->SetWantsToAim(false);
	Body->bIsCrouched = true;
	TestFalse(TEXT("앉아 이동은 내지 않는다"), Noise->IsMakingNoise());
	Body->bIsCrouched = false;
	Movement->SetMovementMode(MOVE_Falling);
	TestFalse(TEXT("공중에서는 내지 않는다"), Noise->IsMakingNoise());
	Movement->SetMovementMode(MOVE_Walking);
	Movement->Velocity = FVector::ZeroVector;
	Events->Reset();
	PDTestWorldUtils::AdvanceTimers(*World, NoiseStep);
	TestEqual(TEXT("서 있으면 알리지 않는다"), Events->Num(), 0);

	// 몸 주인의 달리기 소리 감소(연구 5단계 2.5m)만큼 반경이 준다.
	AbilitySystem->SetNumericAttributeBase(UPDCombatAttributeSet::GetRunNoiseRadiusReductionAttribute(), 250.0f);
	TestEqual(TEXT("감소만큼 반경이 준다"), Noise->GetRadius(), 50.0f, 0.01f);
	Run();
	Events->Reset();
	PDTestWorldUtils::AdvanceTimers(*World, NoiseStep);
	if (TestEqual(TEXT("줄어도 알린다"), Events->Num(), 1))
	{
		TestEqual(TEXT("줄어든 반경을 AI에 준다"), Events->Last().MaxRange, 50.0f, 0.01f);
	}
	// 0 반경은 청각에서 무제한이므로 알리지 않는다.
	AbilitySystem->SetNumericAttributeBase(UPDCombatAttributeSet::GetRunNoiseRadiusReductionAttribute(), 1000.0f);
	TestEqual(TEXT("반경은 0 아래로 내려가지 않는다"), Noise->GetRadius(), 0.0f, 0.01f);
	Events->Reset();
	PDTestWorldUtils::AdvanceTimers(*World, NoiseStep);
	TestEqual(TEXT("반경이 0이면 알리지 않는다"), Events->Num(), 0);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
