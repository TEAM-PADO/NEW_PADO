#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Rules/PDCampRules.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Core/Station/PDStationGameState.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Fragment/PDConsumeInventoryItemFragment.h"
#include "PADO/Item/Fragment/PDConsumeMagazineAmmoFragment.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDItemTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "TPSCharacterBase.h"

namespace PDCampCombatTests
{
	// 시험용 종류다. 실제 아이템 ID(Item.Id.*)와 섞이지 않게 별도 뿌리를 쓴다.
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Test_CampSupply, "Test.Item.CampSupply");

	/** 정거장을 열고 참가자를 명단에 넣는다. 스냅샷은 복제로만 채워지는 값이라 반사로 채운다. */
	FPDStationSnapshot* OpenCamp(UWorld& World, APlayerState* Player)
	{
		APDStationGameState* Station = World.SpawnActor<APDStationGameState>();
		FStructProperty* Property =
			FindFProperty<FStructProperty>(APDStationGameState::StaticClass(), TEXT("Snapshot"));
		if (!Station || !Property || !Player)
		{
			return nullptr;
		}

		World.SetGameState(Station);
		FPDStationSnapshot* Snapshot = Property->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
		Snapshot->Participants.AddDefaulted_GetRef().PlayerState = Player;
		return Snapshot;
	}

	void ApplyDamage(UAbilitySystemComponent& Target, float Amount)
	{
		const FGameplayEffectSpecHandle Spec = Target.MakeOutgoingSpec(
			UPDGE_Damage::StaticClass(),
			1.0f,
			Target.MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, Amount);
		Target.ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}

	float GetHealth(const UAbilitySystemComponent& AbilitySystem)
	{
		return AbilitySystem.GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDCampConsumptionTest,
	"PADO.Camp.Consumption",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 캠프에서는 확인은 그대로 하고 탄창·물품 차감만 건너뛴다. 캠프 밖은 그대로 줄어든다. */
bool FPDCampConsumptionTest::RunTest(const FString& Parameters)
{
	using namespace PDCampCombatTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("시험 월드"), World))
	{
		return false;
	}

	UPDItemDefinition* Supply = PDItemTestUtils::MakeHeldItemDefinition(GetTransientPackage(), 0);
	Supply->ItemId = TAG_Test_CampSupply;
	Supply->MaxStackSize = 10;
	UPDItemDefinition* WeaponDefinition = PDItemTestUtils::MakeHeldItemDefinition(GetTransientPackage(), 3);
	ATPSCharacterBase* User = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	APDWorldItemActor* Weapon = PDItemTestUtils::SpawnHeldItem(*World, *WeaponDefinition);
	FPDStationSnapshot* Camp = User ? OpenCamp(*World, User->GetPlayerState()) : nullptr;
	UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(User);
	UPDWeaponMagazineComponent* Magazine = Weapon ? Weapon->GetMagazineComponent() : nullptr;
	if (!TestNotNull(TEXT("사용자"), User) || !TestNotNull(TEXT("무기"), Weapon) ||
		!TestNotNull(TEXT("탄창"), Magazine) || !TestNotNull(TEXT("캠프"), Camp) ||
		!TestNotNull(TEXT("인벤토리"), Inventory) ||
		!TestTrue(TEXT("물품 카탈로그"), PDCharacterTestUtils::GiveItemCatalog(User, {Supply})))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	TestTrue(TEXT("명단에 있는 사용자는 캠프에 있다"), PDCampRules::IsInCamp(User));
	TestTrue(TEXT("PlayerState로 물어도 같다"), PDCampRules::IsInCamp(User->GetPlayerState()));
	TestFalse(TEXT("없는 사용자는 캠프가 아니다"), PDCampRules::IsInCamp(nullptr));

	FPDActionExecutionContext Context;
	Context.SourceActor = User;
	Context.SourceAbilitySystem = User->GetAbilitySystemComponent();
	Context.EffectSourceObject = Weapon->GetAbilitySourceComponent();
	Context.ExecutionScope = EPDActionExecutionScope::Authority;
	FString Error;

	// 사격: 캠프에서는 몇 발을 쏴도 탄창이 그대로다.
	UPDConsumeMagazineAmmoFragment* Ammo = NewObject<UPDConsumeMagazineAmmoFragment>(GetTransientPackage());
	for (int32 Shot = 0; Shot < 5; ++Shot)
	{
		TestTrue(TEXT("캠프에서도 탄창 확인을 거친다"), Ammo->CanExecute(Context, Error));
		TestTrue(TEXT("캠프 사격은 성공한다(뒤 Fragment가 멈추지 않는다)"), Ammo->Execute(Context));
	}
	TestEqual(TEXT("캠프에서 다섯 발을 쏴도 탄창은 그대로다"), Magazine->GetCurrentMagazineAmmo(), 3);

	Camp->Phase = EPDStationPhase::RaidActive;
	TestFalse(TEXT("레이드 중에는 캠프가 아니다"), PDCampRules::WaivesConsumption(User));
	for (int32 Shot = 0; Shot < 3; ++Shot)
	{
		TestTrue(TEXT("레이드 사격은 한 발씩 쓴다"), Ammo->Execute(Context));
	}
	TestEqual(TEXT("레이드에서 세 발을 쏘면 탄창이 빈다"), Magazine->GetCurrentMagazineAmmo(), 0);

	Camp->Phase = EPDStationPhase::StationOpen;
	TestFalse(TEXT("캠프여도 빈 탄창은 실행 확인에서 거부한다"), Ammo->CanExecute(Context, Error));
	TestFalse(TEXT("캠프여도 빈 탄창은 사용 시작에서 거부한다"),
		Ammo->CanActivateWithPredictedState(Context, Error));

	// 물품(회복품·수류탄): 가방 사용처럼 소유 정의에서 종류를 읽는다.
	UPDConsumeInventoryItemFragment* Use = NewObject<UPDConsumeInventoryItemFragment>(Supply);
	FPDActionExecutionContext UseContext = Context;
	UseContext.EffectSourceObject = nullptr;
	TestTrue(TEXT("물품 2개를 넣는다"),
		Inventory->ServerCreateItem(TAG_Test_CampSupply, 2) == EPDItemContainerResult::Success);
	for (int32 Count = 0; Count < 3; ++Count)
	{
		TestTrue(TEXT("캠프에서도 보유 확인을 거친다"), Use->CanActivateWithPredictedState(UseContext, Error));
		TestTrue(TEXT("캠프 사용은 성공한다"), Use->Execute(UseContext));
	}
	TestEqual(TEXT("캠프에서 세 번 써도 물품 수는 그대로다"), Inventory->CountByItemId(TAG_Test_CampSupply), 2);

	Camp->Participants[0].bLeaving = true;
	TestTrue(TEXT("나가기 승인 뒤 사용은 한 개를 쓴다"), Use->Execute(UseContext));
	TestTrue(TEXT("나가기 승인 뒤 사용은 한 개를 더 쓴다"), Use->Execute(UseContext));
	TestEqual(TEXT("캠프 밖에서는 물품이 줄어든다"), Inventory->CountByItemId(TAG_Test_CampSupply), 0);

	Camp->Participants[0].bLeaving = false;
	TestFalse(TEXT("캠프여도 없는 물품은 쓸 수 없다"), Use->CanActivateWithPredictedState(UseContext, Error));

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDCampHealthTest,
	"PADO.Camp.Health",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 캠프에서는 체력 1에서 멈추고, 마지막 피격 3초 뒤 초당 최대 체력 25%로 다시 찬다. */
bool FPDCampHealthTest::RunTest(const FString& Parameters)
{
	using namespace PDCampCombatTests;
	using PDTestWorldUtils::AdvanceTimers;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	ATPSCharacterBase* Player = World
		? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0.0f, 0.0f, 100.0f))
		: nullptr;
	UAbilitySystemComponent* AbilitySystem = Player ? Player->GetAbilitySystemComponent() : nullptr;
	FPDStationSnapshot* Camp = Player ? OpenCamp(*World, Player->GetPlayerState()) : nullptr;
	if (!TestNotNull(TEXT("플레이어"), Player) || !TestNotNull(TEXT("ASC"), AbilitySystem) ||
		!TestNotNull(TEXT("캠프"), Camp))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}

	TestEqual(TEXT("캠프 밖 하한은 0이다"), PDCampRules::GetMinimumHealth(nullptr, 50.0f), 0.0f);
	TestEqual(TEXT("캠프 하한은 1이다"), PDCampRules::GetMinimumHealth(Player, 50.0f), 1.0f);
	TestEqual(TEXT("하한이 지금 체력보다 높여 주지는 않는다"),
		PDCampRules::GetMinimumHealth(Player, 0.5f), 0.5f);

	ApplyDamage(*AbilitySystem, 500.0f);
	TestEqual(TEXT("캠프에서 큰 피해를 받아도 체력 1에서 멈춘다"), GetHealth(*AbilitySystem), 1.0f);
	TestTrue(TEXT("캠프에서는 죽지 않는다"), Player->IsAlive());
	ApplyDamage(*AbilitySystem, 30.0f);
	TestEqual(TEXT("체력 1에서 더 맞아도 1이다"), GetHealth(*AbilitySystem), 1.0f);

	AdvanceTimers(*World, 2.9f);
	TestEqual(TEXT("마지막 피격 3초 전에는 차지 않는다"), GetHealth(*AbilitySystem), 1.0f);
	AdvanceTimers(*World, 0.15f);
	TestTrue(TEXT("3초가 지나면 차기 시작한다"), GetHealth(*AbilitySystem) > 1.0f);
	AdvanceTimers(*World, 4.0f);
	TestEqual(TEXT("초당 25%로 4초면 최대 체력까지 찬다"), GetHealth(*AbilitySystem), 100.0f);

	ApplyDamage(*AbilitySystem, 50.0f);
	TestEqual(TEXT("다시 맞는다"), GetHealth(*AbilitySystem), 50.0f);
	AdvanceTimers(*World, 2.9f);
	TestEqual(TEXT("다시 맞으면 3초를 처음부터 기다린다"), GetHealth(*AbilitySystem), 50.0f);
	AdvanceTimers(*World, 0.15f);
	const float Recovering = GetHealth(*AbilitySystem);
	TestTrue(TEXT("기다린 뒤 다시 찬다"), Recovering > 50.0f);

	Camp->Participants[0].bLeaving = true;
	AdvanceTimers(*World, 1.0f);
	TestEqual(TEXT("캠프를 벗어나면 회복이 멈춘다"), GetHealth(*AbilitySystem), Recovering);

	ApplyDamage(*AbilitySystem, 500.0f);
	TestEqual(TEXT("캠프 밖에서는 0까지 내려간다"), GetHealth(*AbilitySystem), 0.0f);
	TestFalse(TEXT("캠프 밖에서는 죽는다"), Player->IsAlive());

	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
