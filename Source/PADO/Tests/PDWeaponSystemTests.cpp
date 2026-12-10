#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "PADO/Item/Fragment/PDPlayItemMeshAnimationFragment.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "PADO/AbilitySystem/Fragment/PDApplyMontageHitLagFragment.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Item/Animation/PDAnimNotify_DrawComplete.h"
#include "PADO/Item/Animation/PDAnimNotify_ReloadComplete.h"
#include "PADO/Item/Trait/PDItemDrawTrait.h"
#include "PADO/Character/PDRecoilComponent.h"
#include "PADO/Item/Trait/PDItemRecoilTrait.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISense_Hearing.h"
#include "PADO/AbilitySystem/Fragment/PDReportNoiseFragment.h"
#include "UObject/UnrealType.h"
#include "NativeGameplayTags.h"
#include <limits>

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "GameFramework/SpringArmComponent.h"
#include "PADO/AbilitySystem/Attribute/PDMovementAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AI/Boss/BigOne/PDBigOne.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/AbilitySystem/Effect/PDGE_Heal.h"
#include "PADO/AbilitySystem/Projectile/PDActionProjectile.h"
#include "PADO/AI/RangedEnemy/PDRangedEnemy.h"
#include "PADO/AbilitySystem/Effect/PDGE_MoveSpeedMultiplier.h"
#include "Camera/CameraComponent.h"
#include "TPSCharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "GameplayEffectTypes.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayAbilitySpec.h"
#include "PADO/AbilitySystem/Ability/PDGA_FireAction.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Cue/PDGameplayCueNotify_Tracer.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Definition/PDSingleActionDefinition.h"
#include "PADO/AbilitySystem/Effect/PDGE_ActionCooldown.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/AbilitySystem/Fragment/PDApplyGameplayEffectFragment.h"
#include "PADO/AbilitySystem/Struct/PDActionHookStruct.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"
#include "PADO/AbilitySystem/Targeting/PDSelfTargeting.h"
#include "PADO/AbilitySystem/Targeting/PDSweepTargeting.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Core/PDViewPoint.h"
#include "TPSCharacterBase.h"
#include "TPSAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Settings/PDWeaponClearanceSettings.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDImpactCueTestTypes.h"
#include "PADO/Tests/PDTestWorldUtils.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Inventory/PDInventoryComponent.h"
#include "PADO/Item/Catalog/PDItemCatalog.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/Interface/PDReloadableItem.h"
#include "PADO/Item/Fragment/PDConsumeMagazineAmmoFragment.h"
#include "PADO/AbilitySystem/Fragment/PDExecuteGameplayCueFragment.h"
#include "PADO/Item/Tag/PDItemGameplayTags.h"
#include "PADO/Item/Trait/PDItemMagazineTrait.h"
#include "PADO/Item/Trait/PDItemAmmoTrait.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "TimerManager.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

namespace PDWeaponSystemTests
{
	UPDItemDefinition* MakeMagazineItemDefinition(
		UObject* Outer,
		int32 MagazineCapacity,
		bool bAutomatic)
	{
		UPDItemDefinition* Weapon = NewObject<UPDItemDefinition>(Outer);
		Weapon->ItemId = bAutomatic
			? TAG_PD_Item_Id_Weapon_AssaultRifle
			: TAG_PD_Item_Id_Weapon_SniperRifle;
		Weapon->DisplayName = FText::FromString(
			bAutomatic ? TEXT("Automation Assault Rifle") : TEXT("Automation Sniper Rifle"));
		Weapon->Presentation.StaticMesh = NewObject<UStaticMesh>(Weapon);
		Weapon->Presentation.bSimulatePhysicsInWorld = false;
		UPDItemMagazineTrait* MagazineTrait =
			NewObject<UPDItemMagazineTrait>(Weapon);
		MagazineTrait->Capacity = MagazineCapacity;
		// 몽타주를 넣지 않으면 재장전이 즉시 끝난다. 테스트 World에는 Holder
		// 스켈레탈 메시가 없어 몽타주를 재생할 수 없으므로 이 경로를 쓴다.
		Weapon->Traits.Add(MagazineTrait);

		// Single Action의 자동 반복 옵션(bAutomatic)을 검증하는 정의다. 누르고 있는
		// 동안 활성화를 다시 열고, 반복 주기는 쿨다운과 같은 값이다. 실제 총기
		// 에셋은 Fire Action이며 PDFireActionTests가 따로 검증한다.
		UPDSingleActionDefinition* Action =
			NewObject<UPDSingleActionDefinition>(Weapon);
		Action->ActionTargeting = NewObject<UPDSelfTargeting>(Action);
		if (bAutomatic)
		{
			Action->bAutomatic = true;
			Action->ActionCooldown.CooldownTag =
				FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Weapon.Fire"));
			Action->ActionCooldown.Duration = 0.1f;
		}

		FPDActionHookStruct ConsumeHook;
		ConsumeHook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
		ConsumeHook.Fragments.Add(
			NewObject<UPDConsumeMagazineAmmoFragment>(Action));
		Action->ActionHooks.Add(MoveTemp(ConsumeHook));
		Weapon->UseAction = Action;
		return Weapon;
	}

	/**
	 * 타이머와 월드 시간을 함께 진행시킨다.
	 *
	 * TimerManager만 돌리면 월드 시간이 흐르지 않는다. 쿨다운은 월드 시간으로
	 * 판정하므로, 같이 올리지 않으면 두 번째 발사가 영원히 막힌다. 프레임
	 * 길이도 실제 프레임처럼 맞춰 둔다. 쿨다운이 프레임 오차를 흡수할 때 쓴다.
	 */
	void AdvanceTestWorld(UWorld* World, float DeltaSeconds)
	{
		if (!World)
		{
			return;
		}

		// FTimerManager는 틱 도중에 등록된 타이머를 다음 틱으로 미룬다.
		// 먼저 빈 틱으로 등록을 반영하지 않으면 방금 건 반복 타이머가
		// 시작하지 않는다.
		++GFrameCounter;
		World->GetTimerManager().Tick(UE_KINDA_SMALL_NUMBER);

		++GFrameCounter;
		World->TimeSeconds += DeltaSeconds;
		World->UnpausedTimeSeconds += DeltaSeconds;
		World->DeltaTimeSeconds = DeltaSeconds;
		World->GetTimerManager().Tick(DeltaSeconds);
	}

	// World 준비는 테스트 파일끼리 공유한다.
	using PDTestWorldUtils::CreateTestWorld;
	using PDTestWorldUtils::CreateInitializedTestWorld;
	using PDTestWorldUtils::DestroyTestWorld;

	// 손 소켓 구성은 탈것 테스트와 공유한다.
	using PDCharacterTestUtils::ConfigureHolderSocket;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDItemMagazineDefinitionValidationTest,
	"PADO.Item.Magazine.Definition.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDItemMagazineDefinitionValidationTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FString Error;
	UPDItemDefinition* Assault = MakeMagazineItemDefinition(
		GetTransientPackage(),
		30,
		true);
	UPDItemDefinition* Sniper = MakeMagazineItemDefinition(
		GetTransientPackage(),
		5,
		false);

	TestTrue(TEXT("30발 자동 Single Assault Definition은 유효하다."),
		Assault->Validate(Error));
	TestTrue(TEXT("5발 Single Sniper Definition은 유효하다."),
		Sniper->Validate(Error));

	UPDItemDefinition* AssaultAsset = LoadObject<UPDItemDefinition>(
		nullptr,
		TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle.DA_Item_AssaultRifle"));
	UPDItemDefinition* SniperAsset = LoadObject<UPDItemDefinition>(
		nullptr,
		TEXT("/Game/PADO/Item/Definition/DA_Item_SniperRifle.DA_Item_SniperRifle"));
	// Trait 전환으로 기존 DA의 탄창 직렬화가 끊겼다. 에디터에서 Trait을 다시
	// 넣기 전까지는 여기서 실패한다. 실패가 재저작 필요를 알리는 신호다.
	if (TestNotNull(TEXT("기존 Assault Item DA를 로드한다."), AssaultAsset))
	{
		TestTrue(TEXT("실제 Assault Item DA가 유효하다."), AssaultAsset->Validate(Error));
		const UPDItemMagazineTrait* AssaultMagazine =
			AssaultAsset->FindTrait<UPDItemMagazineTrait>();
		if (TestNotNull(TEXT("Assault Item DA에 탄창 Trait이 있다."), AssaultMagazine))
		{
			// 값은 Plan/데이터/Weapons.csv(Weapon_Rifle)다. 바뀐 내역은 Docs/PatchNotes.md에 있다.
			TestEqual(TEXT("실제 Assault Item DA 탄창은 24발이다."),
				AssaultMagazine->Capacity, 24);
		}

		// 방아쇠로 쏘는 무기는 Fire Action이다. 실패하면 DA 이전이 남았다는 신호다.
		const UPDFireActionDefinition* AssaultFire =
			Cast<UPDFireActionDefinition>(AssaultAsset->UseAction);
		if (TestNotNull(TEXT("실제 Assault Item DA는 Fire Action을 쓴다."), AssaultFire))
		{
			TestTrue(TEXT("실제 Assault Item DA는 자동 사격이다."),
				AssaultFire->FireMode == EPDFireMode::Automatic);
		}
	}
	if (TestNotNull(TEXT("Sniper Item DA를 로드한다."), SniperAsset))
	{
		TestTrue(TEXT("실제 Sniper Item DA가 유효하다."), SniperAsset->Validate(Error));
		const UPDItemMagazineTrait* SniperAssetMagazine =
			SniperAsset->FindTrait<UPDItemMagazineTrait>();
		if (TestNotNull(TEXT("Sniper Item DA에 탄창 Trait이 있다."), SniperAssetMagazine))
		{
			// 값은 Plan/데이터/Weapons.csv(Weapon_Sniper)다.
			TestEqual(TEXT("실제 Sniper Item DA 탄창은 4발이다."),
				SniperAssetMagazine->Capacity, 4);
		}

		const UPDFireActionDefinition* SniperFire =
			Cast<UPDFireActionDefinition>(SniperAsset->UseAction);
		if (TestNotNull(TEXT("실제 Sniper Item DA는 Fire Action을 쓴다."), SniperFire))
		{
			TestTrue(TEXT("실제 Sniper Item DA는 반자동 사격이다."),
				SniperFire->FireMode == EPDFireMode::SemiAutomatic);
		}
	}
	const UPDItemDefinition* ShotgunAsset = LoadObject<UPDItemDefinition>(
		nullptr,
		TEXT("/Game/PADO/Item/Definition/DA_Item_Shotgun.DA_Item_Shotgun"));
	if (TestNotNull(TEXT("Shotgun Item DA를 로드한다."), ShotgunAsset))
	{
		TestTrue(TEXT("실제 Shotgun Item DA가 유효하다."), ShotgunAsset->Validate(Error));
		const UPDItemMagazineTrait* ShotgunMagazine = ShotgunAsset->FindTrait<UPDItemMagazineTrait>();
		const UPDFireActionDefinition* ShotgunFire = Cast<UPDFireActionDefinition>(ShotgunAsset->UseAction);
		// 값은 Plan/데이터/Weapons.csv(Weapon_Shotgun)다.
		if (TestNotNull(TEXT("Shotgun Item DA에 탄창 Trait이 있다."), ShotgunMagazine))
		{
			TestEqual(TEXT("실제 Shotgun Item DA 탄창은 6발이다."), ShotgunMagazine->Capacity, 6);
		}
		if (TestNotNull(TEXT("실제 Shotgun Item DA는 Fire Action을 쓴다."), ShotgunFire))
		{
			TestEqual(TEXT("실제 Shotgun Item DA는 한 발에 산탄 8개다."), ShotgunFire->PelletsPerShot, 8);
			TestTrue(TEXT("실제 Shotgun Item DA는 반자동 사격이다."),
				ShotgunFire->FireMode == EPDFireMode::SemiAutomatic);
			TestTrue(TEXT("산탄 트레이서는 판정 선마다 도는 OnTrace에 있다."),
				ShotgunFire->FindActionHook(TAG_PD_ActionHook_OnTrace) != nullptr);
		}
	}

	UPDItemMagazineTrait* SniperMagazine =
		const_cast<UPDItemMagazineTrait*>(
			Sniper->FindTrait<UPDItemMagazineTrait>());
	if (!TestNotNull(TEXT("Sniper에 탄창 Trait이 있다."), SniperMagazine))
	{
		return false;
	}

	SniperMagazine->Capacity = 0;
	TestFalse(TEXT("0발 탄창은 거부한다."), Sniper->Validate(Error));
	SniperMagazine->Capacity = 5;

	// ReloadSpeed가 0이면 몽타주가 진행하지 않아 재장전이 끝나지 않는다.
	SniperMagazine->ReloadSpeed = 0.0f;
	TestFalse(TEXT("0 이하 ReloadSpeed는 거부한다."), Sniper->Validate(Error));
	SniperMagazine->ReloadSpeed = 1.0f;

	// 몽타주가 없으면 즉시 장전이므로 충전 시각도 0이다.
	TestEqual(TEXT("몽타주가 없으면 충전 시각은 0이다."),
		SniperMagazine->GetReloadCompleteTime(), 0.0f);

	// 같은 Trait이 둘이면 하나가 조용히 무시되므로 저작 단계에서 막는다.
	UPDItemMagazineTrait* DuplicateMagazine =
		NewObject<UPDItemMagazineTrait>(Sniper);
	Sniper->Traits.Add(DuplicateMagazine);
	TestFalse(TEXT("같은 Trait이 중복되면 거부한다."), Sniper->Validate(Error));
	Sniper->Traits.Pop();
	TestTrue(TEXT("중복을 제거하면 다시 유효하다."), Sniper->Validate(Error));
	// 탄약 소비 Fragment 배치는 제작자 재량이다. 없으면 탄약을 소비하지 않을
	// 뿐 게임은 동작하므로 Definition 검증에서 막지 않는다.
	Sniper->UseAction->ActionHooks.Reset();
	TestTrue(
		TEXT("탄약 소비 Fragment가 없어도 Magazine Item Definition은 유효하다."),
		Sniper->Validate(Error));
	// Trait을 빼면 탄창 없는 일반 아이템이 된다.
	Sniper->Traits.Reset();
	TestTrue(TEXT("Trait을 제거한 일반 아이템도 유효하다."),
		Sniper->Validate(Error));
	TestNull(TEXT("제거 후에는 탄창 Trait이 조회되지 않는다."),
		Sniper->FindTrait<UPDItemMagazineTrait>());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDWeaponMagazineLifecycleTest,
	"PADO.Item.Weapon.Magazine.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDWeaponMagazineLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("Weapon 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	APDWorldItemActor* Weapon = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("Holder를 스폰한다."), Holder) &&
		TestNotNull(TEXT("Weapon을 스폰한다."), Weapon))
	{
		TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder));

		UPDItemDefinition* Definition = MakeMagazineItemDefinition(Weapon, 5, false);
		TestTrue(TEXT("Weapon을 5발 탄창으로 초기화한다."),
			Weapon->InitializeItem(Definition));
		UPDWeaponMagazineComponent* Magazine = Weapon->GetMagazineComponent();
		TestNotNull(TEXT("Weapon에 Magazine Component가 있다."), Magazine);
		TestEqual(TEXT("초기 탄창은 가득 차 있다."),
			Magazine->GetCurrentMagazineAmmo(), 5);

		for (int32 ShotIndex = 0; ShotIndex < 5; ++ShotIndex)
		{
			TestTrue(TEXT("남은 탄약이 있으면 한 발을 소비한다."),
				Magazine->TryConsumeRound());
		}
		TestEqual(TEXT("5발 소비 후 탄창은 비어 있다."),
			Magazine->GetCurrentMagazineAmmo(), 0);
		TestFalse(TEXT("빈 탄창에서는 추가 소비할 수 없다."),
			Magazine->TryConsumeRound());

		Weapon->DispatchBeginPlay();
		TestTrue(TEXT("Holder가 Weapon을 줍는다."),
			Holder->GetHeldItemComponent()->TryPickUp(Weapon));

		// 몽타주가 없는 무기는 대기 없이 채운다.
		TestTrue(TEXT("빈 탄창에서 재장전을 시작한다."),
			Magazine->TryStartReload());
		TestFalse(TEXT("몽타주가 없으면 재장전 상태로 머물지 않는다."),
			Magazine->IsReloading());
		TestEqual(TEXT("몽타주가 없으면 즉시 탄창을 최대치로 채운다."),
			Magazine->GetCurrentMagazineAmmo(), 5);
		TestFalse(TEXT("가득 찬 탄창은 재장전을 거부한다."),
			Magazine->TryStartReload());

		// 몽타주를 넣으면 충전 시점을 노티파이가 정한다. 이 World의 Holder는
		// AnimInstance가 없어 재생할 수 없으므로 시작 자체를 거부해야 한다.
		// 상태만 켜두면 노티파이가 오지 않아 영원히 재장전 중이 된다.
		UPDItemMagazineTrait* MagazineTrait =
			const_cast<UPDItemMagazineTrait*>(
				Definition->FindTrait<UPDItemMagazineTrait>());
		if (TestNotNull(TEXT("Definition에서 탄창 Trait을 찾는다."), MagazineTrait))
		{
			TestTrue(TEXT("재장전 검증을 위해 한 발 소비한다."),
				Magazine->TryConsumeRound());
			MagazineTrait->ReloadMontage = NewObject<UAnimMontage>(Definition);
			TestFalse(TEXT("몽타주를 재생할 수 없으면 재장전을 시작하지 않는다."),
				Magazine->TryStartReload());
			TestFalse(TEXT("시작하지 못한 재장전은 상태를 남기지 않는다."),
				Magazine->IsReloading());
			TestEqual(TEXT("시작하지 못하면 탄창도 그대로다."),
				Magazine->GetCurrentMagazineAmmo(), 4);
			MagazineTrait->ReloadMontage = nullptr;
		}

		TestTrue(TEXT("Weapon을 드롭한다."),
			Holder->GetHeldItemComponent()->DropHeldItem(FTransform::Identity));
		TestEqual(TEXT("드롭해도 부분 탄창을 보존한다."),
			Magazine->GetCurrentMagazineAmmo(), 4);

		UPDItemDefinition* PlainItem = NewObject<UPDItemDefinition>(Weapon);
		PlainItem->ItemId = Definition->ItemId;
		PlainItem->DisplayName = FText::FromString(TEXT("Automation Plain Item"));
		PlainItem->Presentation = Definition->Presentation;
		TestTrue(TEXT("같은 Actor를 일반 아이템 Definition으로 전환한다."),
			Weapon->InitializeItem(PlainItem));
		TestNull(TEXT("일반 아이템은 활성 Magazine을 제공하지 않는다."),
			Weapon->GetMagazineComponent());
		TestTrue(TEXT("전환된 일반 아이템을 줍는다."),
			Holder->GetHeldItemComponent()->TryPickUp(Weapon));
		TestFalse(TEXT("일반 아이템은 재장전 요청을 거부한다."),
			IPDReloadableItem::Execute_TryStartReload(Weapon, Holder, FGameplayTag()));
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDWeaponInputFiringTest,
	"PADO.Item.Weapon.Input.FiringModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDWeaponInputFiringTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("발사 입력 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	if (!TestNotNull(TEXT("Holder를 스폰한다."), Holder))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	if (!TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder)))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	UPDHeldItemComponent* HeldItems = Holder->GetHeldItemComponent();

	APDWorldItemActor* Assault = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("Assault Weapon을 스폰한다."), Assault))
	{
		UPDItemDefinition* Definition = MakeMagazineItemDefinition(Assault, 2, true);
		TestTrue(TEXT("연사 무기를 초기화한다."), Assault->InitializeItem(Definition));
		Assault->DispatchBeginPlay();
		TestTrue(TEXT("연사 무기를 줍는다."), HeldItems->TryPickUp(Assault));
		UPDWeaponMagazineComponent* Magazine = Assault->GetMagazineComponent();

		// 자동 발사는 클라이언트가 간격마다 활성화를 다시 여는 방식이다.
		// 한 발이 한 활성화라서 발사마다 신호가 하나씩 나간다.
		int32 LocalShotCount = 0;
		FDelegateHandle ShotHandle = HeldItems->OnLocalShotFired.AddLambda(
			[&LocalShotCount](APDWorldItemActor*) { ++LocalShotCount; });

		TestTrue(TEXT("연사 입력을 누른다."), HeldItems->PressHeldItemUse());
		TestEqual(TEXT("누르는 즉시 첫 발사 신호가 나간다."), LocalShotCount, 1);
		TestEqual(TEXT("Press 직후 첫 발을 소비한다."),
			Magazine->GetCurrentMagazineAmmo(), 1);

		AdvanceTestWorld(TestWorld, 0.11f);
		TestEqual(TEXT("누름 유지 시 두 번째 발사 신호가 나간다."),
			LocalShotCount, 2);
		TestEqual(TEXT("누름 유지 시 두 번째 발을 소비한다."),
			Magazine->GetCurrentMagazineAmmo(), 0);

		AdvanceTestWorld(TestWorld, 0.11f);
		// 빈 탄창은 활성화 자체가 거부된다. 탄약 판정을 Fragment 하나에 두고
		// 양쪽이 같이 보므로, 나가지 않을 발사에 연출이나 반동이 붙지 않는다.
		TestEqual(TEXT("빈 탄창에서는 발사 신호가 나가지 않는다."),
			LocalShotCount, 2);
		TestEqual(TEXT("빈 탄창에서는 탄약이 더 줄지 않는다."),
			Magazine->GetCurrentMagazineAmmo(), 0);

		HeldItems->ReleaseHeldItemUse();
		HeldItems->OnLocalShotFired.Remove(ShotHandle);
		AdvanceTestWorld(TestWorld, 0.11f);
		TestEqual(TEXT("입력을 떼면 반복이 멈춘다."), LocalShotCount, 2);
		TestTrue(TEXT("연사 무기를 드롭한다."),
			HeldItems->DropHeldItem(FTransform::Identity));
	}

	APDWorldItemActor* Sniper = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("Sniper Weapon을 스폰한다."), Sniper))
	{
		UPDItemDefinition* Definition = MakeMagazineItemDefinition(Sniper, 5, false);
		TestTrue(TEXT("단발 무기를 초기화한다."), Sniper->InitializeItem(Definition));
		Sniper->DispatchBeginPlay();
		TestTrue(TEXT("단발 무기를 줍는다."), HeldItems->TryPickUp(Sniper));
		UPDWeaponMagazineComponent* Magazine = Sniper->GetMagazineComponent();
		TestTrue(TEXT("단발 입력을 누른다."), HeldItems->PressHeldItemUse());
		TestEqual(TEXT("Press 한 번에 한 발만 소비한다."),
			Magazine->GetCurrentMagazineAmmo(), 4);
		AdvanceTestWorld(TestWorld, 0.25f);
		TestEqual(TEXT("자동이 아니면 누름 유지 중 추가 발사는 없다."),
			Magazine->GetCurrentMagazineAmmo(), 4);
		HeldItems->ReleaseHeldItemUse();
		TestTrue(TEXT("두 번째 단발 입력을 누른다."),
			HeldItems->PressHeldItemUse());
		TestEqual(TEXT("두 번째 Press에서 한 발을 소비한다."),
			Magazine->GetCurrentMagazineAmmo(), 3);
		HeldItems->ReleaseHeldItemUse();
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDLocalCooldownClockTest,
	"PADO.GAS.Cooldown.LocalClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDLocalCooldownClockTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("쿨다운 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	if (TestNotNull(TEXT("Holder를 스폰한다."), Holder))
	{
		UPDAbilitySystemComponent* AbilitySystem = Holder->GetPDAbilitySystemComponent();
		const FGameplayTag CooldownTag =
			FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Weapon.Fire"));
		auto SetFrame = [TestWorld](double Time, float FrameDelta)
		{
			TestWorld->TimeSeconds = Time;
			TestWorld->DeltaTimeSeconds = FrameDelta;
		};

		SetFrame(0.0, 0.016f);
		AbilitySystem->BeginLocalActionCooldown(CooldownTag, 0.1f);
		TestTrue(TEXT("시작 직후에는 쿨다운 중이다."),
			AbilitySystem->IsLocalActionCooldownActive(CooldownTag));
		TestEqual(TEXT("UI는 로컬 기록의 남은 시간을 본다."),
			AbilitySystem->GetActionCooldownRemaining(CooldownTag), 0.1f, 1.0e-4f);

		SetFrame(0.1, 0.016f);
		TestFalse(TEXT("시작한 시각에서 쿨다운만큼 지나면 끝난다."),
			AbilitySystem->IsLocalActionCooldownActive(CooldownTag));

		// 프레임 단위로 조금 늦게 불린 반복은 예정된 시각에 이어 센다.
		// 호출 시각에서 새로 세면 늦은 만큼 간격이 매번 벌어진다.
		SetFrame(0.13, 0.05f);
		AbilitySystem->BeginLocalActionCooldown(CooldownTag, 0.1f);
		TestEqual(TEXT("한 프레임 안에 늦은 반복은 예정 시각에 이어 센다."),
			AbilitySystem->GetActionCooldownRemaining(CooldownTag), 0.07f, 1.0e-4f);

		// 프레임이 길면 한 프레임에 반복이 둘 이상 몰린다. 둘 다 나가야 반복
		// 속도가 프레임 속도와 무관해진다.
		SetFrame(0.35, 0.16f);
		TestFalse(TEXT("긴 프레임에서 첫 반복은 막히지 않는다."),
			AbilitySystem->IsLocalActionCooldownActive(CooldownTag));
		AbilitySystem->BeginLocalActionCooldown(CooldownTag, 0.1f);
		TestFalse(TEXT("같은 프레임에 몰린 두 번째 반복도 막히지 않는다."),
			AbilitySystem->IsLocalActionCooldownActive(CooldownTag));
		AbilitySystem->BeginLocalActionCooldown(CooldownTag, 0.1f);
		TestTrue(TEXT("밀린 반복을 다 소화하면 다시 쿨다운 중이다."),
			AbilitySystem->IsLocalActionCooldownActive(CooldownTag));

		// 한 프레임 넘게 지나서 누른 입력은 누른 시각부터 센다. 끝난 시각에 이어
		// 세면 다음 입력이 쿨다운보다 짧은 간격으로 나갈 수 있다.
		SetFrame(1.0, 0.016f);
		AbilitySystem->BeginLocalActionCooldown(CooldownTag, 0.1f);
		TestEqual(TEXT("늦게 누른 입력은 누른 시각부터 센다."),
			AbilitySystem->GetActionCooldownRemaining(CooldownTag), 0.1f, 1.0e-4f);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDLocalCooldownOverReplicatedTest,
	"PADO.Item.Weapon.Cooldown.IgnoresLateServerCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDLocalCooldownOverReplicatedTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("쿨다운 발사 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	APDWorldItemActor* Weapon = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("Holder를 스폰한다."), Holder) &&
		TestNotNull(TEXT("무기를 스폰한다."), Weapon))
	{
		UPDAbilitySystemComponent* AbilitySystem = Holder->GetPDAbilitySystemComponent();
		TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder));
		UPDHeldItemComponent* HeldItems = Holder->GetHeldItemComponent();
		UPDItemDefinition* Definition = MakeMagazineItemDefinition(Weapon, 5, true);
		TestTrue(TEXT("쿨다운이 있는 무기를 초기화한다."), Weapon->InitializeItem(Definition));
		Weapon->DispatchBeginPlay();
		TestTrue(TEXT("무기를 줍는다."), HeldItems->TryPickUp(Weapon));
		UPDWeaponMagazineComponent* Magazine = Weapon->GetMagazineComponent();
		const FGameplayTag CooldownTag =
			FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Weapon.Fire"));

		TestTrue(TEXT("첫 발을 쏜다."), HeldItems->PressHeldItemUse());
		HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("첫 발을 소비한다."), Magazine->GetCurrentMagazineAmmo(), 4);

		TestFalse(TEXT("쿨다운 중에는 다시 쏠 수 없다."), HeldItems->PressHeldItemUse());
		TestEqual(TEXT("쿨다운 중에는 탄약이 줄지 않는다."),
			Magazine->GetCurrentMagazineAmmo(), 4);

		// 타이머를 돌리지 않고 시간만 넘긴다. 쿨다운 GE가 아직 남아 있어,
		// 서버 쿨다운이 늦게 끝나는 상황과 같다.
		TestWorld->TimeSeconds += 0.1;
		TestWorld->DeltaTimeSeconds = 0.016f;
		TestTrue(TEXT("쿨다운 GE 태그는 아직 남아 있다."),
			AbilitySystem->HasMatchingGameplayTag(CooldownTag));
		TestTrue(TEXT("로컬 기록이 끝났으면 늦게 끝나는 GE에 막히지 않고 쏜다."),
			HeldItems->PressHeldItemUse());
		HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("두 번째 발을 소비한다."), Magazine->GetCurrentMagazineAmmo(), 3);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDItemInteractionInputTest,
	"PADO.Item.Interaction.PickUpAndDrop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDItemInteractionInputTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	// 상호작용 대상 호출은 인터페이스 이벤트(ProcessEvent)라서, 액터 초기화를
	// 마친 World에서만 실행된다.
	UWorld* TestWorld = CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("상호작용 입력 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	if (!TestNotNull(TEXT("Holder를 스폰한다."), Holder))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	if (!TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder)))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}

	// 플레이어가 주운 무기는 장착칸을 거친다. 모든 무기가 이 정의를 쓴다.
	UPDItemDefinition* WeaponDefinition = MakeMagazineItemDefinition(Holder, 5, false);
	if (!TestTrue(TEXT("인벤토리에 아이템 카탈로그를 준다."),
		PDCharacterTestUtils::GiveItemCatalog(Holder, { WeaponDefinition })))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}

	UPDHeldItemComponent* HeldItems = Holder->GetHeldItemComponent();
	UPDInteractionComponent* Interaction = Holder->GetInteractionComponent();
	// 지금 고를 상호작용 대상이다. 고를 것이 없으면 null이다.
	auto FindTarget = [Interaction]()
	{
		AActor* Target = nullptr;
		UPrimitiveComponent* AimedComponent = nullptr;
		Interaction->FindInteractionTarget(Target, AimedComponent);
		return Target;
	};
	APDWorldItemActor* Item = TestWorld->SpawnActor<APDWorldItemActor>();
	if (!TestNotNull(TEXT("World Item을 스폰한다."), Item))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	TestTrue(TEXT("아이템을 초기화한다."),
		Item->InitializeItem(WeaponDefinition));
	Item->DispatchBeginPlay();

	// 서버 권한에서는 상호작용 요청이 곧바로 확정된다.
	TestTrue(TEXT("상호작용 요청으로 아이템을 줍는다."),
		Interaction->TryInteract());
	TestTrue(TEXT("줍기 후 Held Item이 일치한다."),
		HeldItems->GetHeldItem() == Item);
	TestTrue(TEXT("아이템 상태가 Held로 바뀐다."),
		Item->GetItemState() == EPDWorldItemState::Held);
	TestTrue(TEXT("아이템 Holder가 캐릭터다."),
		Item->GetHolder() == Holder);

	APDWorldItemActor* Second = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("두 번째 World Item을 스폰한다."), Second))
	{
		TestTrue(TEXT("두 번째 아이템을 초기화한다."),
			Second->InitializeItem(WeaponDefinition));
		Second->DispatchBeginPlay();

		// 이미 들고 있으면 손의 아이템은 바뀌지 않는다. 두 번째 무기는 빈 장착칸으로 가고
		// 바닥에서 사라진다(PADO.Inventory.Equipment.PickUpAndSelect).
		Holder->Interact();
		TestTrue(TEXT("보유 중 상호작용 입력이 손의 아이템을 바꾸지 않는다."),
			HeldItems->GetHeldItem() == Item);
		TestTrue(TEXT("두 번째 무기는 장착칸으로 가고 바닥에서 사라진다."),
			Second->IsActorBeingDestroyed());
	}

	// 드롭 입력 경로다.
	Holder->DropHeldItem();
	TestNull(TEXT("드롭 후 Held Item이 비워진다."), HeldItems->GetHeldItem());
	TestTrue(TEXT("드롭한 아이템이 World 상태로 돌아간다."),
		Item->GetItemState() == EPDWorldItemState::World);
	TestNull(TEXT("드롭한 아이템의 Holder가 해제된다."), Item->GetHolder());
	const UPrimitiveComponent* DroppedCollision =
		Cast<UPrimitiveComponent>(Item->GetRootComponent());
	TestTrue(TEXT("바닥에 놓인 아이템은 탄을 막지 않는다."),
		DroppedCollision &&
			DroppedCollision->GetCollisionResponseToChannel(PDCollisionChannel::Weapon) ==
				ECR_Ignore);

	// 내려놓은 위치는 손 닿는 거리 안이므로 다시 집을 수 있다.
	TestTrue(TEXT("드롭 후 다시 주울 수 있다."), Interaction->TryInteract());
	Holder->DropHeldItem();

	// 드롭한 아이템은 캐릭터보다 낮은 바닥에 놓인다. 시선 Sweep이 수평이면
	// 스쳐 지나가므로 근접 후보 선택이 이 경우를 받아 줘야 한다.
	Item->SetActorLocation(
		Holder->GetActorLocation() + FVector(120.0f, 0.0f, -76.0f));
	TestTrue(TEXT("바닥 높이의 드롭 아이템을 근접 후보로 고른다."),
		FindTarget() == Item);

	// 여러 후보가 있으면 가장 가까운 것을 고른다.
	APDWorldItemActor* Farther = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("두 번째 후보를 스폰한다."), Farther))
	{
		TestTrue(TEXT("두 번째 후보를 초기화한다."),
			Farther->InitializeItem(MakeMagazineItemDefinition(Farther, 5, false)));
		Farther->DispatchBeginPlay();
		Farther->SetActorLocation(
			Holder->GetActorLocation() + FVector(200.0f, 0.0f, -76.0f));
		TestTrue(TEXT("가까운 쪽 후보를 고른다."),
			FindTarget() == Item);
		Farther->Destroy();
	}

	// 손 닿는 거리 밖으로 굴러간 아이템은 후보에서 빠진다.
	Item->SetActorLocation(
		Holder->GetActorLocation() +
		FVector(Interaction->GetInteractionReach() + 100.0f, 0.0f, -76.0f));
	TestNull(TEXT("손 닿는 거리 밖 아이템은 고르지 않는다."), FindTarget());

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDGameplayCueTagTest,
	"PADO.Item.Weapon.GameplayCueTags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDGameplayCueTagTest::RunTest(const FString& Parameters)
{
	// Fragment의 Validate가 이 루트 태그를 요구한다. 자식 태그를 등록하면
	// 부모가 자동 생성되므로 별도 선언 없이도 유효해야 한다.
	const FGameplayTag CueRoot =
		FGameplayTag::RequestGameplayTag(TEXT("GameplayCue"), false);
	TestTrue(TEXT("GameplayCue 루트 태그가 존재한다."), CueRoot.IsValid());

	// Config/DefaultGameplayTags.ini에 선언한 태그다. 네이티브가 아니므로
	// ini가 실제로 로드됐는지까지 여기서 확인한다.
	const TCHAR* WeaponCueNames[] = {
		TEXT("GameplayCue.Weapon.AssaultRifle.Fire"),
		TEXT("GameplayCue.Weapon.AssaultRifle.Tracer"),
		TEXT("GameplayCue.Weapon.SniperRifle.Fire"),
		TEXT("GameplayCue.Weapon.SniperRifle.Tracer"),
		TEXT("GameplayCue.Weapon.Impact.Default"),
		TEXT("GameplayCue.Weapon.Impact.Blocked")
	};

	for (const TCHAR* CueName : WeaponCueNames)
	{
		const FGameplayTag CueTag =
			FGameplayTag::RequestGameplayTag(FName(CueName), false);
		if (!TestTrue(
			FString::Printf(TEXT("'%s'가 등록되어 있다."), CueName),
			CueTag.IsValid()))
		{
			continue;
		}
		TestTrue(
			FString::Printf(TEXT("'%s'가 GameplayCue 하위다."), CueName),
			CueTag.MatchesTag(CueRoot));
	}

	// Fragment는 GameplayCue 하위가 아닌 태그를 거부해야 한다.
	UPDExecuteGameplayCueFragment* Fragment =
		NewObject<UPDExecuteGameplayCueFragment>(GetTransientPackage());
	FString Error;
	Fragment->CueTag = FGameplayTag();
	TestFalse(TEXT("빈 CueTag는 거부한다."), Fragment->Validate(Error));

	Fragment->CueTag = TAG_PD_Item_Id_Weapon_AssaultRifle;
	TestFalse(TEXT("GameplayCue 하위가 아닌 태그는 거부한다."),
		Fragment->Validate(Error));

	Fragment->CueTag = FGameplayTag::RequestGameplayTag(
		TEXT("GameplayCue.Weapon.AssaultRifle.Fire"), false);
	TestTrue(TEXT("무기 발사 Cue 태그는 통과한다."), Fragment->Validate(Error));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDAimStateTransitionTest,
	"PADO.Character.Aim.StateTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAimStateTransitionTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("조준 단계 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	if (!TestNotNull(TEXT("Holder를 스폰한다."), Holder))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	if (!TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder)))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}

	// 기본값에서는 무기가 없으면 어떤 단계로도 올라가지 못한다.
	TestFalse(TEXT("맨손에서는 조준 조건을 만족하지 않는다."),
		Holder->CanEnterAimState());
	Holder->StartShouldering();
	TestTrue(TEXT("맨손 견착 입력은 Idle을 유지한다."),
		Holder->GetAimState() == EPDAimState::Idle);
	Holder->ToggleAiming();
	TestTrue(TEXT("맨손 조준 토글은 Idle을 유지한다."),
		Holder->GetAimState() == EPDAimState::Idle);

	UPDHeldItemComponent* HeldItems = Holder->GetHeldItemComponent();
	APDWorldItemActor* Weapon = TestWorld->SpawnActor<APDWorldItemActor>();
	if (!TestNotNull(TEXT("무기를 스폰한다."), Weapon))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	TestTrue(TEXT("무기를 초기화한다."),
		Weapon->InitializeItem(MakeMagazineItemDefinition(Weapon, 5, false)));
	Weapon->DispatchBeginPlay();
	TestTrue(TEXT("무기를 든다."), HeldItems->TryPickUp(Weapon));

	// Idle -> 견착 -> Idle
	Holder->StartShouldering();
	TestTrue(TEXT("누르고 있으면 견착으로 간다."),
		Holder->GetAimState() == EPDAimState::Shouldered);
	Holder->StartShouldering();
	TestTrue(TEXT("견착 진입은 여러 번 호출해도 같다."),
		Holder->GetAimState() == EPDAimState::Shouldered);
	Holder->StopShouldering();
	TestTrue(TEXT("떼면 Idle로 돌아온다."),
		Holder->GetAimState() == EPDAimState::Idle);

	// Idle -> 조준 -> Idle
	Holder->ToggleAiming();
	TestTrue(TEXT("짧게 누르면 조준으로 간다."),
		Holder->GetAimState() == EPDAimState::Aiming);
	Holder->ToggleAiming();
	TestTrue(TEXT("다시 짧게 누르면 Idle로 간다."),
		Holder->GetAimState() == EPDAimState::Idle);

	// 조준 중 꾹 누르면 견착으로 내려오고, 떼면 Idle로 간다.
	Holder->ToggleAiming();
	TestTrue(TEXT("조준을 켠다."),
		Holder->GetAimState() == EPDAimState::Aiming);
	Holder->StartShouldering();
	TestTrue(TEXT("조준 중 누르고 있으면 견착으로 내려온다."),
		Holder->GetAimState() == EPDAimState::Shouldered);
	Holder->StopShouldering();
	TestTrue(TEXT("떼면 Idle로 간다."),
		Holder->GetAimState() == EPDAimState::Idle);

	// 토글로 켠 조준은 입력을 떼도 유지한다.
	Holder->ToggleAiming();
	Holder->StopShouldering();
	TestTrue(TEXT("조준은 Hold 해제로 풀리지 않는다."),
		Holder->GetAimState() == EPDAimState::Aiming);

	// 카메라가 목표 배치로 수렴한다.
	USpringArmComponent* CameraBoom = Holder->CameraBoom;
	UCameraComponent* FollowCamera = Holder->FollowCamera;
	if (TestNotNull(TEXT("Camera Boom을 얻는다."), CameraBoom) &&
		TestNotNull(TEXT("카메라를 얻는다."), FollowCamera))
	{
		const float StartArmLength = CameraBoom->TargetArmLength;
		const float StartFieldOfView = FollowCamera->FieldOfView;
		Holder->SetAimState(EPDAimState::Shouldered);
		for (int32 Step = 0; Step < 120; ++Step)
		{
			Holder->Tick(1.0f / 60.0f);
		}
		TestTrue(TEXT("견착에서 팔 길이가 줄어든다."),
			CameraBoom->TargetArmLength < StartArmLength);
		TestTrue(TEXT("견착에서 시야각이 좁아진다."),
			FollowCamera->FieldOfView < StartFieldOfView);
	}

	// 무기를 잃으면 다음 Tick에서 Idle로 내려간다.
	Holder->SetAimState(EPDAimState::Aiming);
	Holder->DropHeldItem();
	Holder->Tick(1.0f / 60.0f);
	TestTrue(TEXT("무기를 잃으면 Idle로 돌아온다."),
		Holder->GetAimState() == EPDAimState::Idle);

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDMovementAttributeSpeedScaleTest,
	"PADO.Character.Movement.AttributeSpeedScale",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDMovementAttributeSpeedScaleTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("이동 속도 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	if (!TestNotNull(TEXT("Holder를 스폰한다."), Holder) ||
		!TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder)))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}

	UTPSCharacterMovementComponent* Movement = Holder->GetTPSMovement();
	UPDAbilitySystemComponent* AbilitySystem = Holder->GetPDAbilitySystemComponent();
	Movement->MovementMode = MOVE_Walking;

	const float BaseSpeed = AbilitySystem->GetNumericAttribute(
		UPDMovementAttributeSet::GetMoveSpeedAttribute());
	TestEqual(TEXT("Attribute 기본값은 효과 없음을 뜻한다."),
		BaseSpeed, UPDMovementAttributeSet::DefaultMoveSpeed, 0.01f);
	TestEqual(TEXT("효과가 없으면 외부 속도 배율은 1이다."),
		Movement->GetExternalSpeedScale(), 1.0f, 0.001f);
	TestEqual(TEXT("평상시에는 달리기 속도다."),
		Movement->GetMaxSpeed(), Movement->RunningSpeed, 0.01f);

	// 견착과 조준은 같은 조준 의도를 쓰므로 같은 속도로 움직인다.
	UPDHeldItemComponent* HeldItems = Holder->GetHeldItemComponent();
	APDWorldItemActor* Weapon = TestWorld->SpawnActor<APDWorldItemActor>();
	if (!TestNotNull(TEXT("무기를 스폰한다."), Weapon))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	TestTrue(TEXT("무기를 초기화한다."),
		Weapon->InitializeItem(MakeMagazineItemDefinition(Weapon, 5, false)));
	Weapon->DispatchBeginPlay();
	TestTrue(TEXT("무기를 든다."), HeldItems->TryPickUp(Weapon));

	Holder->SetAimState(EPDAimState::Shouldered);
	TestTrue(TEXT("견착에 들어간다."),
		Holder->GetAimState() == EPDAimState::Shouldered);
	const float ShoulderedSpeed = Movement->GetMaxSpeed();
	Holder->SetAimState(EPDAimState::Aiming);
	TestEqual(TEXT("견착과 조준의 이동 속도가 같다."),
		Movement->GetMaxSpeed(), ShoulderedSpeed, 0.01f);
	TestEqual(TEXT("둘 다 조준 속도를 쓴다."),
		ShoulderedSpeed, Movement->AimingSpeed, 0.01f);
	Holder->SetAimState(EPDAimState::Idle);

	// 슬로우는 Attribute 계층에 붙고, 무브먼트에는 기본값에 대한 비율로 곱해진다.
	UPDGE_MoveSpeedMultiplier* SlowEffect =
		NewObject<UPDGE_MoveSpeedMultiplier>(GetTransientPackage());
	FGameplayEffectContextHandle EffectContext = AbilitySystem->MakeEffectContext();
	FGameplayEffectSpec SlowSpec(SlowEffect, EffectContext, 1.0f);
	SlowSpec.SetSetByCallerMagnitude(TAG_PD_Data_MoveSpeed_Multiplier, 0.5f);
	AbilitySystem->ApplyGameplayEffectSpecToSelf(SlowSpec);

	TestEqual(TEXT("50% 슬로우가 Attribute 값을 절반으로 만든다."),
		AbilitySystem->GetNumericAttribute(
			UPDMovementAttributeSet::GetMoveSpeedAttribute()),
		BaseSpeed * 0.5f, 0.01f);
	TestEqual(TEXT("바뀐 Attribute가 무브먼트 배율로 전달된다."),
		Movement->GetExternalSpeedScale(), 0.5f, 0.001f);
	TestEqual(TEXT("슬로우가 달리기 속도에 곱해진다."),
		Movement->GetMaxSpeed(), Movement->RunningSpeed * 0.5f, 0.01f);
	Holder->SetAimState(EPDAimState::Shouldered);
	TestEqual(TEXT("슬로우가 견착 속도에도 곱해진다."),
		Movement->GetMaxSpeed(), Movement->AimingSpeed * 0.5f, 0.01f);

	// 슬로우 두 개는 감소량이 더해지지 않고 곱해져야 한다.
	FGameplayEffectSpec SecondSlowSpec(SlowEffect, EffectContext, 1.0f);
	SecondSlowSpec.SetSetByCallerMagnitude(TAG_PD_Data_MoveSpeed_Multiplier, 0.5f);
	AbilitySystem->ApplyGameplayEffectSpecToSelf(SecondSlowSpec);
	TestEqual(TEXT("슬로우 두 개는 0이 아니라 0.25배가 된다."),
		Movement->GetExternalSpeedScale(), 0.25f, 0.001f);

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDWeaponRecoilTraitTest,
	"PADO.Item.Weapon.Recoil.Trait",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDWeaponRecoilTraitTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	UPDItemDefinition* Weapon = NewObject<UPDItemDefinition>();
	Weapon->ItemId = TAG_PD_Item_Id_Weapon_AssaultRifle;
	Weapon->Presentation.StaticMesh = NewObject<UStaticMesh>(Weapon);
	Weapon->Presentation.bSimulatePhysicsInWorld = false;

	UPDItemRecoilTrait* Recoil = NewObject<UPDItemRecoilTrait>(Weapon);
	Weapon->Traits.Add(Recoil);

	FString Error;
	TestTrue(TEXT("기본 반동 설정은 유효하다."), Weapon->Validate(Error));
	// 기존 무기 DA는 이 값을 저장한 적이 없다. 기본값이 곧 기존 동작이다.
	TestTrue(TEXT("복원은 기본으로 켜져 있다."), Recoil->bEnableRecovery);

	// 범위가 뒤집히면 좌우 반동이 한쪽으로만 나가 저작 의도와 달라진다.
	Recoil->YawPerShotMin = 1.0f;
	Recoil->YawPerShotMax = -1.0f;
	TestFalse(TEXT("좌우 반동 범위가 뒤집히면 거부한다."), Weapon->Validate(Error));
	Recoil->YawPerShotMin = -0.4f;
	Recoil->YawPerShotMax = 0.4f;
	TestTrue(TEXT("범위를 되돌리면 다시 유효하다."), Weapon->Validate(Error));

	// NaN은 컨트롤 회전까지 그대로 전파된다.
	Recoil->PitchPerShot = FMath::Sqrt(-1.0f);
	TestFalse(TEXT("유한하지 않은 반동 수치는 거부한다."), Weapon->Validate(Error));
	Recoil->PitchPerShot = 1.2f;

	// 커브를 안 꽂으면 매 발 같은 배율이다. 나중에 커브만 넣으면 패턴이 된다.
	TestEqual(TEXT("커브가 없으면 첫 발 배율은 1이다."),
		Recoil->GetSprayMultiplier(0), 1.0f);
	TestEqual(TEXT("커브가 없으면 열 번째 발도 배율 1이다."),
		Recoil->GetSprayMultiplier(9), 1.0f);

	// 반동은 선택 기능이다. Trait을 빼면 값 자체가 없다.
	Weapon->Traits.Reset();
	TestNull(TEXT("Trait을 빼면 반동 설정이 조회되지 않는다."),
		Weapon->FindTrait<UPDItemRecoilTrait>());
	TestTrue(TEXT("반동 없는 아이템도 유효하다."), Weapon->Validate(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDWeaponRecoilComponentTest,
	"PADO.Item.Weapon.Recoil.LocalOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDWeaponRecoilComponentTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("반동 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	APDWorldItemActor* Weapon = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("Holder를 스폰한다."), Holder) &&
		TestNotNull(TEXT("Weapon을 스폰한다."), Weapon))
	{
		UPDRecoilComponent* RecoilComponent = Holder->GetRecoilComponent();
		if (TestNotNull(TEXT("캐릭터에 반동 컴포넌트가 있다."), RecoilComponent))
		{
			TestTrue(TEXT("Holder 손 소켓을 구성한다."),
				ConfigureHolderSocket(Holder));
			UPDItemDefinition* Definition =
				MakeMagazineItemDefinition(Weapon, 5, true);
			Definition->Traits.Add(NewObject<UPDItemRecoilTrait>(Definition));
			TestTrue(TEXT("반동 무기를 초기화한다."),
				Weapon->InitializeItem(Definition));

			// 이 World의 Holder는 로컬 조종 Controller가 없다. 반동은 컨트롤
			// 회전 조작이라 그 경우 아무것도 하지 않아야 한다. 서버나 시뮬레이션
			// 프록시에서 돌면 남의 시점을 흔들게 된다.
			Weapon->DispatchBeginPlay();
			TestTrue(TEXT("반동 무기를 줍는다."),
				Holder->GetHeldItemComponent()->TryPickUp(Weapon));
			Holder->GetHeldItemComponent()->PressHeldItemUse();
			TestFalse(TEXT("로컬 조종이 아니면 반동이 쌓이지 않는다."),
				RecoilComponent->HasActiveRecoil());
			Holder->GetHeldItemComponent()->ReleaseHeldItemUse();
		}
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDShotResultContractTest,
	"PADO.Item.Weapon.ShotResult.Contract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDShotResultContractTest::RunTest(const FString& Parameters)
{
	UPDSingleActionDefinition* Action = NewObject<UPDSingleActionDefinition>();
	Action->ActionTargeting = NewObject<UPDAimLineTraceTargeting>(Action);

	UPDExecuteGameplayCueFragment* Tracer =
		NewObject<UPDExecuteGameplayCueFragment>(Action);
	Tracer->CueTag = FGameplayTag::RequestGameplayTag(
		TEXT("GameplayCue.Weapon.AssaultRifle.Fire"), false);
	Tracer->ApplicationScope = EPDActionScope::Source;
	Tracer->bPlayAtShotEnd = true;

	FPDActionHookStruct Hook;
	Hook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
	Hook.Fragments.Add(Tracer);
	Action->ActionHooks.Add(MoveTemp(Hook));

	FString Error;
	TestTrue(TEXT("선을 긋는 Targeting의 OnExecuteStart에서는 이번 발 결과를 쓸 수 있다."),
		Action->ValidateWithActionContract(Error));

	// 결과는 OnExecuteStart에만 온다. 다른 Hook에 두면 조용히 재생되지 않는다.
	Action->ActionHooks[0].HookTag = TAG_PD_ActionHook_OnExecute;
	TestFalse(TEXT("OnExecuteStart가 아닌 Hook에 두면 거부한다."),
		Action->ValidateWithActionContract(Error));
	Action->ActionHooks[0].HookTag = TAG_PD_ActionHook_OnExecuteStart;

	Action->ActionTargeting = NewObject<UPDSelfTargeting>(Action);
	TestFalse(TEXT("결과를 만들지 않는 Targeting이면 거부한다."),
		Action->ValidateWithActionContract(Error));

	// 소켓으로 위치를 덮으면 멈춘 곳이 사라진다.
	Tracer->ItemSocketName = TEXT("Muzzle");
	TestFalse(TEXT("ItemSocketName과 함께 쓰면 거부한다."), Tracer->Validate(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDAimLineTraceShotResultTest,
	"PADO.Item.Weapon.ShotResult.AimLineTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAimLineTraceShotResultTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("판정 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	// 컨트롤러가 없으면 눈높이에서 Actor 정면(+X)으로 쏜다.
	ATPSCharacterBase* Shooter = TestWorld->SpawnActor<ATPSCharacterBase>();
	UPDAimLineTraceTargeting* Targeting =
		NewObject<UPDAimLineTraceTargeting>(GetTransientPackage());
	Targeting->TraceDistance = 1000.0f;
	// 이 테스트는 몸체·가림 판정의 정확한 위치를 검증하므로 퍼짐을 끈다.
	Targeting->ShoulderedSpreadHalfAngle = 0.0f;
	Targeting->AimingSpreadHalfAngle = 0.0f;
	if (TestNotNull(TEXT("사수를 스폰한다."), Shooter))
	{
		FPDActionTargetingContext Context;
		Context.SourceActor = Shooter;

		FPDActionTargetingResult Miss;
		Targeting->GatherTargets(Context, Miss);
		TestTrue(TEXT("빗나가도 이번 발 결과가 있다."), Miss.bHasShotResult);
		TestFalse(TEXT("빗나간 탄은 막히지 않았다."), Miss.ShotResult.bBlockingHit);
		TestEqual(TEXT("빗나간 탄은 사거리 끝에서 멈춘다."),
			Miss.ShotResult.ImpactPoint, Miss.ShotResult.TraceEnd);
		TestEqual(TEXT("사거리는 TraceDistance다."),
			FVector::Dist(Miss.ShotResult.TraceStart, Miss.ShotResult.TraceEnd),
			1000.0, 1.0);

		// 1단계 판정이 벽을 맞히면 끝점이 벽 표면 위에 온다. 그래도 벽에서
		// 멈춰야 한다. 표면에서 딱 끝나는 판정은 오차로 벽을 놓칠 수 있다.
		AActor* Wall = TestWorld->SpawnActor<AActor>();
		UBoxComponent* WallBox = NewObject<UBoxComponent>(Wall);
		WallBox->SetBoxExtent(FVector(10.0f, 300.0f, 300.0f));
		WallBox->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		WallBox->SetWorldLocation(FVector(500.0f, 0.0f, 0.0f));
		Wall->SetRootComponent(WallBox);
		WallBox->RegisterComponent();

		FPDActionTargetingResult WallHit;
		Targeting->GatherTargets(Context, WallHit);
		TestTrue(TEXT("벽에 쏜 탄은 막힌다."), WallHit.ShotResult.bBlockingHit);
		TestTrue(TEXT("벽에서 멈춘다."), WallHit.ShotResult.GetActor() == Wall);
		TestEqual(TEXT("벽 앞면에서 멈춘다."),
			WallHit.ShotResult.ImpactPoint.X, 490.0, 1.0);
		TestEqual(TEXT("벽은 대상이 아니다."), WallHit.Targets.Num(), 0);

		// 탄은 캡슐이 아니라 몸체(메시의 물리 몸체)에 맞는다. 몸체는 메시와 같은
		// CharacterMesh 프로필의 상자로 대신한다. 선이 지나는 높이에 둔다.
		FVector EyeLocation;
		FRotator EyeRotation;
		Shooter->GetActorEyesViewPoint(EyeLocation, EyeRotation);
		ATPSCharacterBase* Target = TestWorld->SpawnActor<ATPSCharacterBase>(
			FVector(300.0f, 0.0f, 0.0f),
			FRotator::ZeroRotator);
		UBoxComponent* Body = Target ? NewObject<UBoxComponent>(Target) : nullptr;
		if (TestNotNull(TEXT("대상을 스폰한다."), Target) &&
			TestNotNull(TEXT("대상 몸체를 만든다."), Body))
		{
			Body->SetBoxExtent(FVector(10.0f, 8.0f, 20.0f));
			Body->SetCollisionProfileName(TEXT("CharacterMesh"));
			Body->SetupAttachment(Target->GetRootComponent());
			Body->RegisterComponent();

			// 몸체가 옆에 비켜 있으면 선은 캡슐 안의 빈 곳만 지나간다. 빗나가서 벽에 맞는다.
			Body->SetWorldLocation(FVector(300.0f, 30.0f, EyeLocation.Z));
			FPDActionTargetingResult GapMiss;
			Targeting->GatherTargets(Context, GapMiss);
			TestEqual(TEXT("캡슐만 지나는 탄은 대상을 맞히지 않는다."),
				GapMiss.Targets.Num(), 0);
			TestTrue(TEXT("캡슐을 지난 탄은 벽에서 멈춘다."),
				GapMiss.ShotResult.GetActor() == Wall);

			// 벽 앞 대상의 몸체에 맞으면 대상에서 멈춘다. 대상을 지나 벽까지 가지 않는다.
			Body->SetWorldLocation(FVector(300.0f, 0.0f, EyeLocation.Z));
			FPDActionTargetingResult TargetHit;
			Targeting->GatherTargets(Context, TargetHit);
			TestEqual(TEXT("대상 하나를 맞힌다."), TargetHit.Targets.Num(), 1);
			TestTrue(TEXT("맞은 곳은 몸체다."),
				TargetHit.Targets.Num() == 1 &&
					TargetHit.Targets[0].HitResult.GetComponent() == Body);
			TestTrue(TEXT("대상에 맞은 탄도 막힌 것이다."),
				TargetHit.ShotResult.bBlockingHit);
			TestTrue(TEXT("대상에서 멈춘다."),
				TargetHit.ShotResult.GetActor() == Target);
			TestTrue(TEXT("벽보다 앞에서 멈춘다."),
				TargetHit.ShotResult.ImpactPoint.X < 490.0);
		}
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDShotChannelProfileTest,
	"PADO.Item.Weapon.ShotChannel.Profiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDShotChannelProfileTest::RunTest(const FString& Parameters)
{
	// 탄 판정 규칙은 DefaultEngine.ini의 채널·프로필 설정에 달려 있다. 코드의 채널
	// 번호와 설정이 어긋나거나 프로필 반응이 바뀌면 여기서 드러난다.
	UCollisionProfile* Profiles = UCollisionProfile::Get();
	TestTrue(TEXT("코드의 탄 채널이 설정의 Weapon 채널이다."),
		Profiles->ReturnChannelNameFromContainerIndex(PDCollisionChannel::Weapon) ==
			FName(TEXT("Weapon")));

	auto WeaponResponse = [Profiles](const TCHAR* ProfileName) -> int32
	{
		FCollisionResponseTemplate Template;
		return Profiles->GetProfileTemplate(ProfileName, Template)
			? static_cast<int32>(
				Template.ResponseToChannels.GetResponse(PDCollisionChannel::Weapon))
			: INDEX_NONE;
	};
	const int32 Ignore = static_cast<int32>(ECR_Ignore);
	const int32 Block = static_cast<int32>(ECR_Block);
	TestEqual(TEXT("캐릭터 캡슐은 탄을 지나보낸다."), WeaponResponse(TEXT("Pawn")), Ignore);
	TestEqual(TEXT("캐릭터 메시는 탄을 막는다."), WeaponResponse(TEXT("CharacterMesh")), Block);
	TestEqual(TEXT("시체(래그돌)는 탄을 막는다."), WeaponResponse(TEXT("Ragdoll")), Block);
	TestEqual(TEXT("벽은 탄을 막는다."), WeaponResponse(TEXT("BlockAll")), Block);
	TestEqual(TEXT("트리거는 탄을 막지 않는다."), WeaponResponse(TEXT("Trigger")), Ignore);
	TestEqual(TEXT("보이지 않는 벽은 탄을 막지 않는다."),
		WeaponResponse(TEXT("InvisibleWall")), Ignore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDProjectileCollisionProfileTest,
	"PADO.Item.Projectile.CollisionProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDProjectileCollisionProfileTest::RunTest(const FString& Parameters)
{
	// APDActionProjectile이 이름으로 지정하는 프로필이다. 없으면 엔진이 구 컴포넌트
	// 기본값(OverlapAllDynamic)을 남겨 투사체가 아무것에도 막히지 않는다.
	FCollisionResponseTemplate Template;
	if (!TestTrue(TEXT("PDProjectile 프로필이 정의돼 있다."),
		UCollisionProfile::Get()->GetProfileTemplate(TEXT("PDProjectile"), Template)))
	{
		return false;
	}

	auto Response = [&Template](ECollisionChannel Channel)
	{
		return static_cast<int32>(Template.ResponseToChannels.GetResponse(Channel));
	};
	const int32 Ignore = static_cast<int32>(ECR_Ignore);
	const int32 Block = static_cast<int32>(ECR_Block);
	TestTrue(TEXT("판정만 쓰고 물리 시뮬레이션은 하지 않는다."),
		Template.CollisionEnabled == ECollisionEnabled::QueryOnly);
	TestTrue(TEXT("움직이는 월드 물체다."), Template.ObjectType == ECC_WorldDynamic);
	TestEqual(TEXT("지형에 막힌다."), Response(ECC_WorldStatic), Block);
	TestEqual(TEXT("물체에 막힌다."), Response(ECC_WorldDynamic), Block);
	TestEqual(TEXT("캐릭터 캡슐에 막힌다."), Response(ECC_Pawn), Block);
	TestEqual(TEXT("탄은 투사체를 지나간다."), Response(PDCollisionChannel::Weapon), Ignore);
	TestEqual(TEXT("카메라는 투사체를 지나간다."), Response(ECC_Camera), Ignore);
	TestEqual(TEXT("시야 검사는 투사체를 지나간다."), Response(ECC_Visibility), Ignore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDSweepBodyHitTest,
	"PADO.Item.Melee.Sweep.BodyHit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDSweepBodyHitTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("근접 판정 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	// 사수 정면(+X)으로 기준점 높이에서 반지름 20의 구를 200cm 쓸어간다.
	ATPSCharacterBase* Attacker = TestWorld->SpawnActor<ATPSCharacterBase>();
	UPDSweepTargeting* Targeting = NewObject<UPDSweepTargeting>(GetTransientPackage());
	Targeting->Shape = EPDSweepShape::Sphere;
	Targeting->SweepRadius = 20.0f;
	Targeting->SweepDistance = 200.0f;
	Targeting->StartForwardOffset = 0.0f;
	Targeting->HeightOffset = 0.0f;
	Targeting->MaxTargets = 2;

	// 몸체는 메시와 같은 CharacterMesh 프로필의 상자로 대신한다.
	auto SpawnBodyTarget = [TestWorld](const FVector& Location, UBoxComponent*& OutBody)
	{
		ATPSCharacterBase* Target =
			TestWorld->SpawnActor<ATPSCharacterBase>(Location, FRotator::ZeroRotator);
		OutBody = Target ? NewObject<UBoxComponent>(Target) : nullptr;
		if (OutBody)
		{
			OutBody->SetBoxExtent(FVector(10.0f, 8.0f, 20.0f));
			OutBody->SetCollisionProfileName(TEXT("CharacterMesh"));
			OutBody->SetupAttachment(Target->GetRootComponent());
			OutBody->RegisterComponent();
			OutBody->SetWorldLocation(Location);
		}
		return Target;
	};

	UBoxComponent* BackBody = nullptr;
	ATPSCharacterBase* BackTarget = SpawnBodyTarget(FVector(150.0f, 0.0f, 0.0f), BackBody);
	if (TestNotNull(TEXT("공격자를 스폰한다."), Attacker) &&
		TestNotNull(TEXT("대상과 몸체를 만든다."), BackBody))
	{
		FPDActionTargetingContext Context;
		Context.SourceActor = Attacker;

		// 몸체가 옆에 비켜 있으면 구는 캡슐만 스친다. 대상이 아니다.
		BackBody->SetWorldLocation(FVector(150.0f, 70.0f, 0.0f));
		FPDActionTargetingResult CapsuleOnly;
		Targeting->GatherTargets(Context, CapsuleOnly);
		TestEqual(TEXT("캡슐만 스친 대상은 맞지 않는다."), CapsuleOnly.Targets.Num(), 0);

		// 몸체에 닿으면 맞는다. 맞은 곳은 몸체다.
		BackBody->SetWorldLocation(FVector(150.0f, 0.0f, 0.0f));
		FPDActionTargetingResult BodyHit;
		Targeting->GatherTargets(Context, BodyHit);
		TestEqual(TEXT("몸체에 닿은 대상 하나를 맞힌다."), BodyHit.Targets.Num(), 1);
		TestTrue(TEXT("맞은 곳은 대상의 몸체다."),
			BodyHit.Targets.Num() == 1 &&
				BodyHit.Targets[0].Actor == BackTarget &&
				BodyHit.Targets[0].HitResult.GetComponent() == BackBody);

		// 앞에 선 다른 캐릭터의 몸은 뒤 대상을 가리지 않는다. 둘 다 맞는다.
		UBoxComponent* FrontBody = nullptr;
		ATPSCharacterBase* FrontTarget =
			SpawnBodyTarget(FVector(80.0f, 0.0f, 0.0f), FrontBody);
		if (TestNotNull(TEXT("앞 대상과 몸체를 만든다."), FrontBody))
		{
			FPDActionTargetingResult BothHit;
			Targeting->GatherTargets(Context, BothHit);
			TestEqual(TEXT("앞뒤 두 대상을 모두 맞힌다."), BothHit.Targets.Num(), 2);
			TestTrue(TEXT("가까운 대상이 먼저다."),
				BothHit.Targets.Num() == 2 && BothHit.Targets[0].Actor == FrontTarget);
		}
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDTracerCueTest,
	"PADO.Item.Weapon.TracerCue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDTracerCueTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	// 렌더링할 수 없는 환경(-nullrhi, 데디케이티드 서버)에서는 엔진이 Niagara
	// 컴포넌트를 만들지 않는다. 검증할 대상이 없으므로 건너뛴다.
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("렌더링할 수 없는 환경이라 트레이서 Cue 검증을 건너뜁니다."));
		return true;
	}

	UNiagaraSystem* TracerSystem = LoadObject<UNiagaraSystem>(
		nullptr,
		TEXT("/Game/KIC/VFX/Gun/BulletLaser/NS_BulletTracer.NS_BulletTracer"));
	UNiagaraSystem* ImpactSystem = LoadObject<UNiagaraSystem>(
		nullptr,
		TEXT("/Game/KIC/Trap/LaserTrap/NS_LaserSpark1.NS_LaserSpark1"));
	if (!TestNotNull(TEXT("트레이서 Niagara System을 로드한다."), TracerSystem) ||
		!TestNotNull(TEXT("탄착 Niagara System을 로드한다."), ImpactSystem))
	{
		return false;
	}

	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("트레이서 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	auto FindComponents = [TestWorld](const UNiagaraSystem* System)
	{
		TArray<UNiagaraComponent*> Found;
		for (TObjectIterator<UNiagaraComponent> It; It; ++It)
		{
			if (IsValid(*It) && It->GetWorld() == TestWorld && It->GetAsset() == System)
			{
				Found.Add(*It);
			}
		}
		return Found;
	};

	AActor* Shooter = TestWorld->SpawnActor<AActor>();
	APDWorldItemActor* Weapon = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("사수를 스폰한다."), Shooter) &&
		TestNotNull(TEXT("무기를 스폰한다."), Weapon))
	{
		UPDItemDefinition* Definition = MakeMagazineItemDefinition(Weapon, 30, true);
		UStaticMeshSocket* MuzzleSocket =
			NewObject<UStaticMeshSocket>(Definition->Presentation.StaticMesh);
		MuzzleSocket->SocketName = TEXT("Muzzle");
		MuzzleSocket->RelativeLocation = FVector(50.0f, 0.0f, 0.0f);
		Definition->Presentation.StaticMesh->Sockets.Add(MuzzleSocket);
		TestTrue(TEXT("총구 소켓이 있는 무기를 초기화한다."), Weapon->InitializeItem(Definition));
		Weapon->SetActorLocation(FVector(0.0f, 0.0f, 100.0f));
		const FVector Muzzle = Weapon->GetItemMesh()->GetSocketLocation(TEXT("Muzzle"));

		UPDGameplayCueNotify_Tracer* Notify =
			NewObject<UPDGameplayCueNotify_Tracer>(GetTransientPackage());
		Notify->TracerSystem = TracerSystem;
		Notify->ImpactSystem = ImpactSystem;
		Notify->TracerSpeed = 10000.0f;

		// 판정 시작점을 총구와 다르게 둔다. 출발점은 판정이 아니라 이 화면의
		// 총구여야 한다.
		auto MakeShotCue = [Shooter, Weapon](const FVector& StopPoint, bool bBlocked, AActor* StoppedOn = nullptr)
		{
			FHitResult Shot(FVector(0.0f, 0.0f, 160.0f), FVector(3000.0f, 0.0f, 100.0f));
			Shot.bBlockingHit = bBlocked;
			Shot.HitObjectHandle = FActorInstanceHandle(StoppedOn);
			Shot.Location = StopPoint;
			Shot.ImpactPoint = StopPoint;
			Shot.Normal = FVector(-1.0f, 0.0f, 0.0f);
			Shot.ImpactNormal = Shot.Normal;

			FGameplayEffectContextHandle Context(new FGameplayEffectContext());
			Context.AddInstigator(Shooter, Weapon);
			Context.AddHitResult(Shot, true);
			FGameplayCueParameters CueParameters(Context);
			CueParameters.EffectCauser = Weapon;
			return CueParameters;
		};

		const FVector WallPoint(1000.0f, 0.0f, 100.0f);
		TestTrue(TEXT("막힌 탄의 Cue를 처리한다."),
			Notify->OnExecute(Shooter, MakeShotCue(WallPoint, true)));

		TArray<UNiagaraComponent*> Tracers = FindComponents(TracerSystem);
		if (TestEqual(TEXT("트레이서를 하나 스폰한다."), Tracers.Num(), 1))
		{
			TestEqual(TEXT("트레이서는 총구에서 출발한다."),
				Tracers[0]->GetComponentLocation(), Muzzle, 0.1f);
			TestNull(TEXT("트레이서는 총에 붙지 않는다."),
				Tracers[0]->GetAttachParent());
			bool bHasEnd = false;
			const FVector TracerEnd =
				Tracers[0]->GetVariablePosition(TEXT("TracerEnd"), bHasEnd);
			TestTrue(TEXT("트레이서에 끝점을 넘긴다."), bHasEnd);
			TestEqual(TEXT("끝점은 이번 발이 멈춘 곳이다."), TracerEnd, WallPoint, 0.1f);
		}

		// 탄착은 탄 머리가 끝점에 닿을 때 나온다. 950cm / 10000cm/s = 0.095초.
		TestEqual(TEXT("탄착은 바로 나오지 않는다."), FindComponents(ImpactSystem).Num(), 0);
		AdvanceTestWorld(TestWorld, 0.05f);
		TestEqual(TEXT("도착 전에는 탄착이 없다."), FindComponents(ImpactSystem).Num(), 0);
		AdvanceTestWorld(TestWorld, 0.1f);
		TArray<UNiagaraComponent*> Impacts = FindComponents(ImpactSystem);
		if (TestEqual(TEXT("도착하면 탄착이 하나 나온다."), Impacts.Num(), 1))
		{
			TestEqual(TEXT("탄착은 끝점에서 나온다."),
				Impacts[0]->GetComponentLocation(), WallPoint, 0.1f);
		}

		// 빗나간 탄은 허공에서 멈췄다. 트레이서만 날리고 탄착은 없다.
		TestTrue(TEXT("빗나간 탄의 Cue를 처리한다."),
			Notify->OnExecute(Shooter, MakeShotCue(FVector(3000.0f, 0.0f, 100.0f), false)));
		AdvanceTestWorld(TestWorld, 1.0f);
		TestEqual(TEXT("빗나간 탄은 탄착을 남기지 않는다."),
			FindComponents(ImpactSystem).Num(), 1);

		// 대상에 맞아 멈춘 탄의 탄착은 대상 쪽 Cue가 맡는다. 트레이서만 날린다.
		const int32 TracersBeforeTargetHit = FindComponents(TracerSystem).Num();
		TestTrue(TEXT("대상에 맞은 탄의 Cue를 처리한다."),
			Notify->OnExecute(Shooter, MakeShotCue(WallPoint, true, Weapon)));
		TestEqual(TEXT("대상에 맞은 탄도 트레이서는 날린다."),
			FindComponents(TracerSystem).Num(), TracersBeforeTargetHit + 1);
		AdvanceTestWorld(TestWorld, 1.0f);
		TestEqual(TEXT("대상에 맞은 탄은 트레이서 탄착을 내지 않는다."),
			FindComponents(ImpactSystem).Num(), 1);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

namespace PDFireActionTests
{
	using namespace PDWeaponSystemTests;
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_DamageAmmo_Basic, "Test.AmmoDamage.Basic");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_DamageAmmo_Advanced, "Test.AmmoDamage.Advanced");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_DamageAmmo_Caliber, "Test.AmmoDamage.Caliber");

	constexpr double Frame60 = 1.0 / 60.0;

	UPDItemDefinition* MakeFireItemDefinition(
		UObject* Outer,
		int32 MagazineCapacity,
		EPDFireMode FireMode,
		float ShotInterval)
	{
		UPDItemDefinition* Weapon = NewObject<UPDItemDefinition>(Outer);
		Weapon->ItemId = TAG_PD_Item_Id_Weapon_AssaultRifle;
		Weapon->DisplayName = FText::FromString(TEXT("Automation Fire Weapon"));
		Weapon->Presentation.StaticMesh = NewObject<UStaticMesh>(Weapon);
		Weapon->Presentation.bSimulatePhysicsInWorld = false;
		UPDItemMagazineTrait* MagazineTrait =
			NewObject<UPDItemMagazineTrait>(Weapon);
		MagazineTrait->Capacity = MagazineCapacity;
		Weapon->Traits.Add(MagazineTrait);

		UPDFireActionDefinition* Action =
			NewObject<UPDFireActionDefinition>(Weapon);
		Action->ActionTargeting = NewObject<UPDSelfTargeting>(Action);
		Action->FireMode = FireMode;
		Action->ShotInterval = ShotInterval;

		FPDActionHookStruct ConsumeHook;
		ConsumeHook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
		ConsumeHook.Fragments.Add(
			NewObject<UPDConsumeMagazineAmmoFragment>(Action));
		Action->ActionHooks.Add(MoveTemp(ConsumeHook));
		Weapon->UseAction = Action;
		return Weapon;
	}

	/**
	 * 월드 시간과 타이머를 같은 양만큼 진행한다. 발사 일정은 월드 시간으로 발
	 * 시각을 정하고 타이머로 깨어나므로, 둘이 어긋나면 발이 프레임 단위로 밀려
	 * 셈이 흔들린다. 앞 프레임에 건 타이머를 먼저 반영하려고 빈 틱을 한 번 돈다.
	 */
	void AdvanceFrame(UWorld* World, double DeltaSeconds)
	{
		++GFrameCounter;
		World->GetTimerManager().Tick(0.0f);

		++GFrameCounter;
		World->TimeSeconds += DeltaSeconds;
		World->UnpausedTimeSeconds += DeltaSeconds;
		World->DeltaTimeSeconds = static_cast<float>(DeltaSeconds);
		World->GetTimerManager().Tick(static_cast<float>(DeltaSeconds));
	}

	void AdvanceFrames(UWorld* World, double DeltaSeconds, int32 FrameCount)
	{
		for (int32 Index = 0; Index < FrameCount; ++Index)
		{
			AdvanceFrame(World, DeltaSeconds);
		}
	}

	/** Fire Action 무기를 든 사수 한 명이다. 로컬 발사 신호를 센다. */
	struct FFireRig
	{
		UWorld* World = nullptr;
		ATPSCharacterBase* Holder = nullptr;
		APDWorldItemActor* Weapon = nullptr;
		UPDHeldItemComponent* HeldItems = nullptr;
		UPDWeaponMagazineComponent* Magazine = nullptr;
		int32 ShotCount = 0;
		FDelegateHandle ShotHandle;

		bool SetUp(TFunctionRef<UPDItemDefinition*(UObject*)> MakeDefinition)
		{
			FWorldContext* WorldContext = nullptr;
			World = CreateTestWorld(WorldContext);
			if (!World)
			{
				return false;
			}

			Holder = PDCharacterTestUtils::SpawnPlayerCharacter(World);
			Weapon = World->SpawnActor<APDWorldItemActor>();
			if (!Holder || !Weapon)
			{
				return false;
			}

			if (!ConfigureHolderSocket(Holder) ||
				!Weapon->InitializeItem(MakeDefinition(Weapon)))
			{
				return false;
			}

			Weapon->DispatchBeginPlay();
			HeldItems = Holder->GetHeldItemComponent();
			if (!HeldItems->TryPickUp(Weapon))
			{
				return false;
			}

			// 총은 견착·조준 상태에서만 쏜다. 사격 검증은 견착한 상태에서 시작한다.
			Holder->SetAimState(EPDAimState::Shouldered);
			Magazine = Weapon->GetMagazineComponent();
			ShotHandle = HeldItems->OnLocalShotFired.AddLambda(
				[this](APDWorldItemActor*) { ++ShotCount; });
			return Magazine != nullptr;
		}

		void TearDown()
		{
			if (HeldItems)
			{
				HeldItems->OnLocalShotFired.Remove(ShotHandle);
			}
			DestroyTestWorld(World);
			World = nullptr;
		}

		FGameplayAbilitySpecHandle GetAbilityHandle() const
		{
			return Weapon->GetAbilitySourceComponent()->GetGrantedAbilityHandle();
		}

		UPDGA_FireAction* FindFireAction() const
		{
			const FGameplayAbilitySpec* Spec =
				Holder->GetPDAbilitySystemComponent()->FindAbilitySpecFromHandle(
					GetAbilityHandle());
			return Spec ? Cast<UPDGA_FireAction>(Spec->GetPrimaryInstance()) : nullptr;
		}

		/** 서버가 받을 발 묶음이다. 대상이 있으면 발마다 그 대상에 맞힌다. */
		FPDFireShotBatchStruct MakeBatch(
			int32 FirstShotIndex,
			int32 BatchShotCount,
			AActor* HitTarget) const
		{
			FPDFireShotBatchStruct Batch;
			Batch.AbilityHandle = GetAbilityHandle();
			Batch.SourceObject = Weapon->GetAbilitySourceComponent();
			for (int32 Offset = 0; Offset < BatchShotCount; ++Offset)
			{
				FPDFireShotStruct& Shot = Batch.Shots.AddDefaulted_GetRef();
				Shot.ShotIndex = FirstShotIndex + Offset;
				// 산탄이 아닌 총기의 발은 판정 선이 하나다.
				FPDFireShotTraceStruct& Trace = Shot.Traces.AddDefaulted_GetRef();
				if (HitTarget)
				{
					const FHitResult Hit(
						HitTarget,
						nullptr,
						HitTarget->GetActorLocation(),
						FVector::BackwardVector);
					Trace.Hits.Add(FPDFireShotHitStruct::Make(HitTarget, &Hit));
				}
			}
			return Batch;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFireActionWallClearanceTest,
	"PADO.Item.Weapon.FireAction.WallClearance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionWallClearanceTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	// Use known margins for the original regression, restoring the project's tuning
	// when this test ends. Changing this CDO below must affect independent weapons.
	UPDWeaponClearanceSettings* Settings = GetMutableDefault<UPDWeaponClearanceSettings>();
	AddInfo(FString::Printf(TEXT("Shared settings: Project/%s/%s; Radius=%gcm, Margin=%gcm, Hysteresis=%gcm"),
		*Settings->GetCategoryName().ToString(), *Settings->GetSectionName().ToString(),
		Settings->WeaponClearanceRadius, Settings->WeaponClearanceMargin, Settings->WeaponClearanceHysteresis));
	TGuardValue<float> SavedRadius(Settings->WeaponClearanceRadius, 4.0f);
	TGuardValue<float> SavedMargin(Settings->WeaponClearanceMargin, 8.0f);
	TGuardValue<float> SavedHysteresis(Settings->WeaponClearanceHysteresis, 8.0f);
	const auto MakeWeapon = [](UObject* Outer)
	{
		UPDItemDefinition* Item = MakeFireItemDefinition(Outer, 30, EPDFireMode::Automatic, 0.1f);
		Item->Presentation.HeldPose = EPDHeldPose::AssaultRifle;
		UPDFireActionDefinition* Fire = CastChecked<UPDFireActionDefinition>(Item->UseAction);
		Fire->ActionTargeting = NewObject<UPDAimLineTraceTargeting>(Fire);
		UStaticMeshSocket* Muzzle = NewObject<UStaticMeshSocket>(Item->Presentation.StaticMesh);
		Muzzle->SocketName = TEXT("Muzzle");
		Muzzle->RelativeLocation = FVector(60.0f, 0.0f, 0.0f);
		Item->Presentation.StaticMesh->Sockets.Add(Muzzle);
		return Item;
	};
	FFireRig Rig;
	if (!TestTrue(TEXT("Create a firearm with a 60cm barrel"), Rig.SetUp(MakeWeapon)))
	{
		Rig.TearDown();
		return false;
	}

	AActor* Wall = Rig.World->SpawnActor<AActor>();
	UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(1.0f, 200.0f, 200.0f));
	Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Box->RegisterComponent();
	Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(50.0f, 0.0f, 0.0f));
	UPDGA_FireAction* Action = Rig.FindFireAction();
	if (!TestNotNull(TEXT("Active fire action"), Action))
	{
		Rig.TearDown();
		return false;
	}
	UTPSAnimInstance* Anim = NewObject<UTPSAnimInstance>(Rig.Holder->GetMesh());
	Anim->NativeInitializeAnimation();
	Anim->CurrentDatabaseTags = { UTPSAnimInstance::GetWeaponBodyDatabaseTag() };
	// Unaimed rifle locomotion already supplies its arms. Entering/leaving wall carry
	// must change only the target of the existing interpolated upper-body blend.
	Rig.Holder->SetAimState(EPDAimState::Idle);
	Rig.Holder->GetCharacterMovement()->Velocity = FVector(250.0f, 0.0f, 0.0f);
	for (const bool bNearWall : { false, true, false })
	{
		Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(bNearWall ? 50.0f : 250.0f, 0.0f, 0.0f));
		Anim->NativeUpdateAnimation(static_cast<float>(Frame60));
		TestEqual(TEXT("Unaimed movement detects wall entry and release"), Anim->bWeaponObstructed, bNearWall);
		TestEqual(TEXT("Wall carry changes the common upper-body blend target"), Anim->TPSAimWeight, bNearWall ? 1.0f : 0.0f);
		TestEqual(TEXT("Wall carry never overrides the locomotion arms directly"), Anim->TPSHoldArmsWeight, 0.0f);
		TestTrue(TEXT("Unaimed movement keeps its requested Idle state"), Rig.Holder->GetAimState() == EPDAimState::Idle);
	}
	Rig.Holder->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(50.0f, 0.0f, 0.0f));
	for (const EPDAimState State : { EPDAimState::Shouldered, EPDAimState::Aiming })
	{
		Rig.Holder->SetAimState(State);
		// No animation/character tick runs before the first trigger: the shot gate must query now.
		TestTrue(TEXT("A thin wall blocks the first shot before pose update"),
			Action->TryFireLocalShot() == EPDFireShotOutcome::Blocked);
		TestEqual(TEXT("Blocked shots do not consume ammunition"), Rig.Magazine->GetCurrentMagazineAmmo(), 30);
		TestEqual(TEXT("Blocked shots do not emit the recoil/presentation signal"), Rig.ShotCount, 0);
		Anim->NativeUpdateAnimation(static_cast<float>(Frame60));
		TestTrue(TEXT("Animation sees the same wall obstruction"), Anim->bWeaponObstructed);
		TestTrue(TEXT("Existing carry Idle is selected"), Anim->AimState == EPDAimState::Idle);
		TestTrue(TEXT("The player's requested aim state is preserved"), Rig.Holder->GetAimState() == State);
		TestEqual(TEXT("Carry pose covers the upper body even for WeaponBody locomotion"), Anim->TPSAimWeight, 1.0f);
		TestEqual(TEXT("Carry arms use the common upper-body blend"), Anim->TPSHoldArmsWeight, 0.0f);
		TestEqual(TEXT("Lowered weapon uses the carry grip"), Anim->SelectLeftHandGrip(), FName(TEXT("LH_Default")));
	}

	// Turning the mesh to the carry pose cannot make the obstruction disappear.
	Rig.Weapon->GetItemMesh()->SetWorldRotation(FRotator(0.0f, 90.0f, 0.0f));
	TestTrue(TEXT("Lowering/turning the gun does not release the wall block"), Rig.HeldItems->IsFireObstructed());
	const float Edge = Rig.Holder->GetCapsuleComponent()->GetScaledCapsuleRadius() + 60.0f
		+ Settings->WeaponClearanceMargin + Settings->WeaponClearanceRadius + 4.0f;
	Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(Edge, 0.0f, 0.0f));
	TestTrue(TEXT("Small retreat retains the block at the release boundary"), Rig.HeldItems->IsFireObstructed());
	Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(Edge + 30.0f, 0.0f, 0.0f));
	TestFalse(TEXT("Enough clearance releases the block"), Rig.HeldItems->IsFireObstructed());
	Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(Edge, 0.0f, 0.0f));
	TestFalse(TEXT("Entry threshold differs from release threshold"), Rig.HeldItems->IsFireObstructed());
	Anim->NativeUpdateAnimation(static_cast<float>(Frame60));
	TestTrue(TEXT("Aiming returns automatically without replacing input"), Anim->AimState == EPDAimState::Aiming);
	TestEqual(TEXT("WeaponBody locomotion regains its own arms"), Anim->TPSHoldArmsWeight, 0.0f);
	TestTrue(TEXT("Normal firing resumes"), Action->TryFireLocalShot() == EPDFireShotOutcome::Fired);
	TestEqual(TEXT("Only the unblocked shot consumes ammunition"), Rig.Magazine->GetCurrentMagazineAmmo(), 29);

	Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(-50.0f, 0.0f, 0.0f));
	TestFalse(TEXT("A wall behind the character does not lower the gun"), Rig.HeldItems->IsFireObstructed());
	Box->SetBoxExtent(FVector(200.0f, 1.0f, 200.0f));
	Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(0.0f, 50.0f, 0.0f));
	TestFalse(TEXT("A wall beside the clear barrel path does not lower the gun"), Rig.HeldItems->IsFireObstructed());

	FFireRig LongGun;
	if (TestTrue(TEXT("Create an independent firearm with a longer barrel"), LongGun.SetUp([&](UObject* Outer)
	{
		UPDItemDefinition* Item = MakeWeapon(Outer);
		Item->Presentation.HeldPose = EPDHeldPose::SniperRifle;
		Item->Presentation.StaticMesh->Sockets[0]->RelativeLocation.X = 90.0f;
		return Item;
	})))
	{
		AActor* OtherWall = LongGun.World->SpawnActor<AActor>();
		UBoxComponent* OtherBox = NewObject<UBoxComponent>(OtherWall);
		OtherWall->SetRootComponent(OtherBox);
		OtherBox->SetBoxExtent(FVector(1.0f, 200.0f, 200.0f));
		OtherBox->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		OtherBox->RegisterComponent();
		Box->SetBoxExtent(FVector(1.0f, 200.0f, 200.0f));
		Box->SetWorldLocation(Rig.Holder->GetActorLocation() + FVector(115.0f, 0.0f, 0.0f));
		OtherBox->SetWorldLocation(LongGun.Holder->GetActorLocation() + FVector(145.0f, 0.0f, 0.0f));
		Settings->WeaponClearanceRadius = 2.0f;
		Settings->WeaponClearanceMargin = 0.0f;
		Settings->WeaponClearanceHysteresis = 2.0f;
		TestFalse(TEXT("Short gun is clear with the common tight margins"), Rig.HeldItems->IsFireObstructed());
		TestFalse(TEXT("Long gun is clear with the same common margins"), LongGun.HeldItems->IsFireObstructed());
		Settings->WeaponClearanceMargin = 40.0f;
		TestTrue(TEXT("One settings edit immediately blocks the already-held short gun"), Rig.HeldItems->IsFireObstructed());
		TestTrue(TEXT("The same settings edit also blocks the independent long gun"), LongGun.HeldItems->IsFireObstructed());
		Settings->WeaponClearanceMargin = 0.0f;
		TestFalse(TEXT("Lowering the common margin releases the short gun"), Rig.HeldItems->IsFireObstructed());
		TestFalse(TEXT("Lowering the common margin also releases the long gun"), LongGun.HeldItems->IsFireObstructed());
		OtherBox->SetWorldLocation(LongGun.Holder->GetActorLocation() + FVector(115.0f, 0.0f, 0.0f));
		TestTrue(TEXT("Longer weapon geometry still needs more space with identical settings"), LongGun.HeldItems->IsFireObstructed());
	}
	LongGun.TearDown();
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionScheduleTest,
	"PADO.Item.Weapon.FireAction.Schedule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionScheduleTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;

	struct FFrameCase
	{
		const TCHAR* Name;
		TArray<double> FramePattern;
	};
	const FFrameCase FrameCases[] = {
		{ TEXT("60fps"), { Frame60 } },
		{ TEXT("30fps"), { 1.0 / 30.0 } },
		{ TEXT("144fps"), { 1.0 / 144.0 } },
		{ TEXT("불규칙 프레임"), { 0.005, 0.03, 0.012, 0.041 } }
	};

	// 발 간격 0.1초 자동이면 0.95초 동안 0, 0.1, ..., 0.9초에 쏜다. 프레임 길이와
	// 무관하게 10발이어야 한다. 한 프레임이 발 간격보다 짧은 경우만 다룬다.
	for (const FFrameCase& FrameCase : FrameCases)
	{
		FFireRig Rig;
		if (!TestTrue(
			FString::Printf(TEXT("%s: 자동 무기를 든다."), FrameCase.Name),
			Rig.SetUp([](UObject* Outer)
			{
				return MakeFireItemDefinition(Outer, 100, EPDFireMode::Automatic, 0.1f);
			})))
		{
			Rig.TearDown();
			continue;
		}

		UPDGA_FireAction* FireAction = Rig.FindFireAction();
		TestTrue(
			FString::Printf(TEXT("%s: 무기를 들면 Fire Action이 활성화된다."), FrameCase.Name),
			FireAction && FireAction->IsActive());

		TestTrue(TEXT("방아쇠를 당긴다."), Rig.HeldItems->PressHeldItemUse());
		TestEqual(
			FString::Printf(TEXT("%s: 누르는 즉시 첫 발이 나간다."), FrameCase.Name),
			Rig.ShotCount,
			1);

		double Elapsed = 0.0;
		int32 FrameIndex = 0;
		constexpr double Duration = 0.95;
		while (Elapsed < Duration - UE_KINDA_SMALL_NUMBER)
		{
			const double Delta = FMath::Min(
				FrameCase.FramePattern[FrameIndex++ % FrameCase.FramePattern.Num()],
				Duration - Elapsed);
			AdvanceFrame(Rig.World, Delta);
			Elapsed += Delta;
		}

		TestEqual(
			FString::Printf(TEXT("%s: 0.95초 동안 10발이다."), FrameCase.Name),
			Rig.ShotCount,
			10);
		TestEqual(
			FString::Printf(TEXT("%s: 쏜 만큼 탄약을 쓴다."), FrameCase.Name),
			Rig.Magazine->GetCurrentMagazineAmmo(),
			90);

		Rig.HeldItems->ReleaseHeldItemUse();
		AdvanceFrames(Rig.World, Frame60, 30);
		TestEqual(
			FString::Printf(TEXT("%s: 떼면 멈춘다."), FrameCase.Name),
			Rig.ShotCount,
			10);
		Rig.TearDown();
	}

	// 발 간격이 프레임보다 짧으면 한 프레임에 여러 발이 나간다. 그래도 연사력은
	// 발 간격대로다. 0.02초 간격을 30fps로 0.9667초 돌리면 0, 0.02, ..., 0.96초의
	// 49발이다.
	FFireRig FastRig;
	if (TestTrue(
		TEXT("발 간격이 프레임보다 짧은 무기를 든다."),
		FastRig.SetUp([](UObject* Outer)
		{
			return MakeFireItemDefinition(Outer, 100, EPDFireMode::Automatic, 0.02f);
		})))
	{
		FastRig.HeldItems->PressHeldItemUse();
		AdvanceFrames(FastRig.World, 1.0 / 30.0, 2);
		TestEqual(TEXT("두 번째 프레임에는 두 발이 함께 나간다."), FastRig.ShotCount, 4);
		AdvanceFrames(FastRig.World, 1.0 / 30.0, 27);
		TestEqual(TEXT("프레임보다 짧은 간격도 연사력이 줄지 않는다."), FastRig.ShotCount, 49);
		FastRig.HeldItems->ReleaseHeldItemUse();
	}
	FastRig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionLateSourceTest,
	"PADO.Item.Weapon.FireAction.LateSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionLateSourceTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;

	// 소유 클라이언트에는 Spec과 활성화 알림이 무기 Actor보다 먼저 도착할 수 있다.
	// 그동안 Spec의 SourceObject는 비어 있다. 그 순서를 한 머신에서 만든다.
	FFireRig Rig;
	if (!TestTrue(
		TEXT("반자동 무기를 든다."),
		Rig.SetUp([](UObject* Outer)
		{
			return MakeFireItemDefinition(Outer, 10, EPDFireMode::SemiAutomatic, 0.1f);
		})))
	{
		Rig.TearDown();
		return false;
	}

	const FBoolProperty* RespectsRemoteEnd = FindFProperty<FBoolProperty>(
		UGameplayAbility::StaticClass(),
		TEXT("bServerRespectsRemoteAbilityCancellation"));
	TestTrue(
		TEXT("서버의 Fire Action은 소유 클라이언트의 종료 알림을 따라 끝나지 않는다."),
		RespectsRemoteEnd &&
		!RespectsRemoteEnd->GetPropertyValue_InContainer(GetDefault<UPDGA_FireAction>()));

	UPDAbilitySystemComponent* AbilitySystem = Rig.Holder->GetPDAbilitySystemComponent();
	UPDAbilitySourceComponent* Source = Rig.Weapon->GetAbilitySourceComponent();
	AActor* AbilityOwner = AbilitySystem->GetOwnerActor();

	// 서버가 켠 활성화를 걷어 내고 소유 클라이언트가 받은 Spec처럼 다시 부여한다.
	// ASC 소유자가 권한이 아니면 Fire Action은 부여만으로 활성화하지 않는다.
	TestTrue(TEXT("서버가 한 부여를 회수한다."), Source->Revoke(true));
	AbilityOwner->SetRole(ROLE_AutonomousProxy);
	const bool bGranted = Source->GrantToAbilitySystem(AbilitySystem);
	const FGameplayAbilitySpecHandle Handle = Rig.GetAbilityHandle();
	FGameplayAbilitySpec* Spec = AbilitySystem->FindAbilitySpecFromHandle(Handle);
	if (!TestTrue(TEXT("소유 클라이언트의 Spec을 만든다."), bGranted && Spec))
	{
		AbilityOwner->SetRole(ROLE_Authority);
		Rig.TearDown();
		return false;
	}
	TestFalse(
		TEXT("소유 클라이언트의 Spec은 활성화 알림을 받기 전에는 비활성이다."),
		Spec->IsActive());

	// 무기 Actor가 도착하기 전에 서버의 활성화 알림을 받는다.
	Spec->SourceObject = nullptr;
	AbilitySystem->ClientActivateAbilitySucceed_Implementation(Handle, FPredictionKey());

	UPDGA_FireAction* FireAction = Rig.FindFireAction();
	TestTrue(
		TEXT("무기 Actor보다 활성화 알림이 먼저 와도 Fire Action이 끝나지 않는다."),
		FireAction && FireAction->IsActive());

	Rig.HeldItems->PressHeldItemUse();
	TestEqual(TEXT("무기 Actor가 도착하기 전에는 쏘지 않는다."), Rig.ShotCount, 0);
	Rig.HeldItems->ReleaseHeldItemUse();

	// 무기 Actor가 도착하면 Source의 Binding 복제 알림이 불린다. 테스트 World에는
	// 컨트롤러가 없어 권한이 있어야 조종하는 머신으로 보므로 권한을 먼저 되돌린다.
	AbilityOwner->SetRole(ROLE_Authority);
	UFunction* OnRepBinding = Source->FindFunction(TEXT("OnRep_BindingState"));
	if (TestNotNull(TEXT("Source가 Binding 복제 알림을 받는다."), OnRepBinding))
	{
		Source->ProcessEvent(OnRepBinding, nullptr);
	}

	TestTrue(
		TEXT("무기 Actor가 도착하면 Spec이 그 Source를 가리킨다."),
		Spec->SourceObject.Get() == Source);
	TestTrue(
		TEXT("무기 Actor가 도착한 뒤에도 Fire Action은 활성이다."),
		FireAction && FireAction->IsActive());

	Rig.HeldItems->PressHeldItemUse();
	TestEqual(TEXT("무기 Actor가 도착한 뒤에는 쏜다."), Rig.ShotCount, 1);
	Rig.HeldItems->ReleaseHeldItemUse();

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionTriggerModesTest,
	"PADO.Item.Weapon.FireAction.TriggerModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionTriggerModesTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;

	FFireRig SemiRig;
	if (TestTrue(
		TEXT("반자동 무기를 든다."),
		SemiRig.SetUp([](UObject* Outer)
		{
			return MakeFireItemDefinition(Outer, 30, EPDFireMode::SemiAutomatic, 0.25f);
		})))
	{
		UPDHeldItemComponent* HeldItems = SemiRig.HeldItems;
		HeldItems->PressHeldItemUse();
		HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("반자동은 누를 때 한 발이다."), SemiRig.ShotCount, 1);

		AdvanceFrames(SemiRig.World, Frame60, 6);
		HeldItems->PressHeldItemUse();
		HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("준비 전에 누른 입력은 버린다."), SemiRig.ShotCount, 1);

		AdvanceFrames(SemiRig.World, Frame60, 12);
		HeldItems->PressHeldItemUse();
		TestEqual(TEXT("준비된 뒤 누르면 바로 나간다."), SemiRig.ShotCount, 2);
		AdvanceFrames(SemiRig.World, Frame60, 60);
		TestEqual(TEXT("반자동은 누르고 있어도 더 쏘지 않는다."), SemiRig.ShotCount, 2);
		HeldItems->ReleaseHeldItemUse();
	}
	SemiRig.TearDown();

	FFireRig BurstRig;
	if (TestTrue(
		TEXT("점사 무기를 든다."),
		BurstRig.SetUp([](UObject* Outer)
		{
			UPDItemDefinition* Definition =
				MakeFireItemDefinition(Outer, 30, EPDFireMode::Burst, 0.05f);
			UPDFireActionDefinition* Action =
				CastChecked<UPDFireActionDefinition>(Definition->UseAction);
			Action->BurstCount = 3;
			Action->BurstCooldown = 0.3f;
			return Definition;
		})))
	{
		UPDHeldItemComponent* HeldItems = BurstRig.HeldItems;
		HeldItems->PressHeldItemUse();
		HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("점사는 누르는 즉시 첫 발이 나간다."), BurstRig.ShotCount, 1);

		// 0.05, 0.1초에 나머지 두 발이 나간다. 중간에 떼도 끝까지 쏜다.
		AdvanceFrames(BurstRig.World, Frame60, 12);
		TestEqual(TEXT("점사는 떼도 정해진 발 수를 모두 쏜다."), BurstRig.ShotCount, 3);

		// 마지막 발(0.1초) 뒤 0.3초가 지나야 다음 점사다.
		HeldItems->PressHeldItemUse();
		HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("점사 대기 중에 누른 입력은 버린다."), BurstRig.ShotCount, 3);

		AdvanceFrames(BurstRig.World, Frame60, 15);
		HeldItems->PressHeldItemUse();
		AdvanceFrames(BurstRig.World, Frame60, 12);
		TestEqual(TEXT("대기가 끝나면 다음 점사를 쏜다."), BurstRig.ShotCount, 6);
		AdvanceFrames(BurstRig.World, Frame60, 60);
		TestEqual(TEXT("점사는 누르고 있어도 한 번뿐이다."), BurstRig.ShotCount, 6);
		HeldItems->ReleaseHeldItemUse();
	}
	BurstRig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionShotGateTest,
	"PADO.Item.Weapon.FireAction.ShotGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionShotGateTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;

	FFireRig Rig;
	if (TestTrue(
		TEXT("3발 자동 무기를 든다."),
		Rig.SetUp([](UObject* Outer)
		{
			return MakeFireItemDefinition(Outer, 3, EPDFireMode::Automatic, 0.1f);
		})))
	{
		UPDHeldItemComponent* HeldItems = Rig.HeldItems;
		UPDAbilitySystemComponent* AbilitySystem =
			Rig.Holder->GetPDAbilitySystemComponent();

		HeldItems->PressHeldItemUse();
		AdvanceFrames(Rig.World, Frame60, 60);
		TestEqual(TEXT("탄약만큼만 쏜다."), Rig.ShotCount, 3);
		TestEqual(TEXT("탄창이 비었다."), Rig.Magazine->GetCurrentMagazineAmmo(), 0);
		UPDGA_FireAction* Fire = Rig.FindFireAction();
		if (TestNotNull(TEXT("활성 Fire Action이 있다."), Fire))
		{
			TestTrue(TEXT("빈 탄창 실패를 구분한다."), Fire->TryFireLocalShot() == EPDFireShotOutcome::EmptyMagazine);
			Rig.Magazine->MarkReloadRequested();
			TestTrue(TEXT("재장전 요청 중에는 빈 총 연출을 내지 않는다."), Fire->TryFireLocalShot() == EPDFireShotOutcome::Exhausted);
			Rig.Magazine->ClearReloadRequest();
			Rig.Holder->SetAimState(EPDAimState::Idle);
			TestTrue(TEXT("견착하지 않았으면 빈 탄창보다 상태 막힘이 우선이다."), Fire->TryFireLocalShot() == EPDFireShotOutcome::Blocked);
			Rig.Holder->SetAimState(EPDAimState::Shouldered);
			TestEqual(TEXT("빈 총 시도는 발사 신호를 내지 않는다."), Rig.ShotCount, 3);
		}

		// 탄약 소진은 방아쇠 입력을 끝낸다. 재장전 뒤 누르고 있던 채로 이어 쏘지 않는다.
		// 서버의 재장전이다. 인터페이스 경로(Execute_TryStartReload)는 Actor가
		// 초기화되지 않은 테스트 World에서 ProcessEvent가 건너뛰므로 직접 부른다.
		TestTrue(TEXT("재장전한다."), Rig.Magazine->TryStartReload());
		TestEqual(TEXT("재장전으로 탄창이 찬다."), Rig.Magazine->GetCurrentMagazineAmmo(), 3);
		AdvanceFrames(Rig.World, Frame60, 30);
		TestEqual(TEXT("재장전 뒤에는 다시 눌러야 쏜다."), Rig.ShotCount, 3);

		HeldItems->ReleaseHeldItemUse();
		HeldItems->PressHeldItemUse();
		TestEqual(TEXT("다시 누르면 쏜다."), Rig.ShotCount, 4);

		// Block은 발사만 멈추고 방아쇠 상태는 유지한다. 풀리면 이어 쏜다.
		const FGameplayTagContainer ActionTags(TAG_PD_Ability_Action);
		AbilitySystem->BlockAbilitiesWithTags(ActionTags);
		AdvanceFrames(Rig.World, Frame60, 30);
		TestEqual(TEXT("막힌 동안에는 쏘지 않는다."), Rig.ShotCount, 4);
		TestEqual(TEXT("막힌 동안에는 탄약이 줄지 않는다."),
			Rig.Magazine->GetCurrentMagazineAmmo(), 2);

		AbilitySystem->UnBlockAbilitiesWithTags(ActionTags);
		AdvanceFrames(Rig.World, Frame60, 20);
		TestEqual(TEXT("풀리면 누르고 있던 사격이 이어진다."), Rig.ShotCount, 6);
		TestEqual(TEXT("이어 쏜 만큼 탄약을 쓴다."),
			Rig.Magazine->GetCurrentMagazineAmmo(), 0);
		HeldItems->ReleaseHeldItemUse();
	}
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionAimRequiredTest,
	"PADO.Item.Weapon.FireAction.AimRequired",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionAimRequiredTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;

	// 자동 무기: 평상시에는 막히고, 누르고 있던 방아쇠는 견착하면 이어진다.
	FFireRig Automatic;
	if (TestTrue(
		TEXT("10발 자동 무기를 든다."),
		Automatic.SetUp([](UObject* Outer)
		{
			return MakeFireItemDefinition(Outer, 10, EPDFireMode::Automatic, 0.1f);
		})))
	{
		UPDHeldItemComponent* HeldItems = Automatic.HeldItems;
		Automatic.Holder->SetAimState(EPDAimState::Idle);
		HeldItems->PressHeldItemUse();
		AdvanceFrames(Automatic.World, Frame60, 30);
		TestEqual(TEXT("평상시에는 쏘지 않는다."), Automatic.ShotCount, 0);
		TestEqual(TEXT("평상시에는 탄약이 줄지 않는다."),
			Automatic.Magazine->GetCurrentMagazineAmmo(), 10);

		Automatic.Holder->SetAimState(EPDAimState::Shouldered);
		AdvanceFrames(Automatic.World, Frame60, 12);
		const int32 ShoulderedShots = Automatic.ShotCount;
		TestTrue(TEXT("견착하면 누르고 있던 사격이 이어진다."), ShoulderedShots > 0);

		Automatic.Holder->SetAimState(EPDAimState::Idle);
		AdvanceFrames(Automatic.World, Frame60, 30);
		TestEqual(TEXT("견착을 풀면 사격이 멈춘다."), Automatic.ShotCount, ShoulderedShots);

		Automatic.Holder->SetAimState(EPDAimState::Aiming);
		AdvanceFrames(Automatic.World, Frame60, 12);
		TestTrue(TEXT("조준하면 다시 이어진다."), Automatic.ShotCount > ShoulderedShots);
		HeldItems->ReleaseHeldItemUse();
	}
	Automatic.TearDown();

	// 반자동 무기: 평상시에 누른 입력은 버린다. 견착한 뒤 다시 눌러야 쏜다.
	FFireRig SemiAutomatic;
	if (TestTrue(
		TEXT("5발 반자동 무기를 든다."),
		SemiAutomatic.SetUp([](UObject* Outer)
		{
			return MakeFireItemDefinition(Outer, 5, EPDFireMode::SemiAutomatic, 0.1f);
		})))
	{
		UPDHeldItemComponent* HeldItems = SemiAutomatic.HeldItems;
		SemiAutomatic.Holder->SetAimState(EPDAimState::Idle);
		HeldItems->PressHeldItemUse();
		SemiAutomatic.Holder->SetAimState(EPDAimState::Shouldered);
		AdvanceFrames(SemiAutomatic.World, Frame60, 30);
		TestEqual(TEXT("평상시에 누른 반자동 입력은 버린다."), SemiAutomatic.ShotCount, 0);

		HeldItems->ReleaseHeldItemUse();
		HeldItems->PressHeldItemUse();
		TestEqual(TEXT("견착한 뒤 다시 누르면 쏜다."), SemiAutomatic.ShotCount, 1);
		HeldItems->ReleaseHeldItemUse();
	}
	SemiAutomatic.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionServerProcessingTest,
	"PADO.Item.Weapon.FireAction.ServerProcessing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionServerProcessingTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;

	// 맞은 횟수를 대상의 태그 수로 센다. 지속 GE 하나가 태그 하나를 붙인다.
	const FGameplayTag HitMarkTag =
		FGameplayTag::RequestGameplayTag(TEXT("Cooldown.Weapon.Fire"));

	FFireRig Rig;
	if (!TestTrue(
		TEXT("대상에게 결과를 주는 무기를 든다."),
		Rig.SetUp([HitMarkTag](UObject* Outer)
		{
			UPDItemDefinition* Definition =
				MakeFireItemDefinition(Outer, 30, EPDFireMode::Automatic, 0.1f);
			UPDAbilityDefinition* Action = Definition->UseAction;
			UPDApplyGameplayEffectFragment* Mark =
				NewObject<UPDApplyGameplayEffectFragment>(Action);
			Mark->EffectRecipe.EffectClass = UPDGE_ActionCooldown::StaticClass();
			Mark->EffectRecipe.DynamicGrantedTags.AddTag(HitMarkTag);
			FPDSetByCallerValueStruct& Duration =
				Mark->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
			Duration.DataTag = TAG_PD_Data_Cooldown_Duration;
			Duration.Magnitude = 60.0f;

			FPDActionHookStruct ExecuteHook;
			ExecuteHook.HookTag = TAG_PD_ActionHook_OnExecute;
			ExecuteHook.Fragments.Add(Mark);
			Action->ActionHooks.Add(MoveTemp(ExecuteHook));
			return Definition;
		})))
	{
		Rig.TearDown();
		return false;
	}

	ATPSCharacterBase* Target = PDCharacterTestUtils::SpawnPlayerCharacter(
		Rig.World,
		FVector(300.0f, 0.0f, 0.0f));
	UPDGA_FireAction* FireAction = Rig.FindFireAction();
	if (TestNotNull(TEXT("대상을 스폰한다."), Target) &&
		TestNotNull(TEXT("활성 Fire Action을 찾는다."), FireAction))
	{
		UPDAbilitySystemComponent* TargetAbilitySystem =
			Target->GetPDAbilitySystemComponent();
		UPDWeaponMagazineComponent* Magazine = Rig.Magazine;

		// 받은 판정을 다시 추적하지 않고 그대로 적용한다. 대상은 사수 뒤에 있지만
		// 기록이 맞았다고 하면 맞은 것이다.
		FireAction->ProcessShotBatch(Rig.MakeBatch(1, 2, Target));
		TestEqual(TEXT("발마다 탄약을 쓴다."), Magazine->GetCurrentMagazineAmmo(), 28);
		TestEqual(TEXT("기록된 명중을 발마다 적용한다."),
			TargetAbilitySystem->GetTagCount(HitMarkTag), 2);

		// 명중의 주체는 사수의 PlayerState, 물리적 원인은 무기다. 사수의 몸이
		// 먼저 사라져도 주체가 남도록 Instigator에 몸을 넣지 않는다.
		const TArray<FActiveGameplayEffectHandle> HitEffects =
			TargetAbilitySystem->GetActiveEffects(FGameplayEffectQuery());
		if (TestTrue(TEXT("명중 효과가 대상에 남아 있다."), HitEffects.Num() > 0))
		{
			const FActiveGameplayEffect* HitEffect =
				TargetAbilitySystem->GetActiveGameplayEffect(HitEffects[0]);
			const FGameplayEffectContextHandle HitContext = HitEffect
				? HitEffect->Spec.GetContext()
				: FGameplayEffectContextHandle();
			TestTrue(TEXT("명중의 Instigator는 사수의 PlayerState다."),
				HitContext.GetInstigator() == Rig.Holder->GetPlayerState());
			TestTrue(TEXT("명중의 EffectCauser는 무기다."),
				HitContext.GetEffectCauser() == Rig.Weapon);
			TestTrue(TEXT("명중의 Instigator ASC는 사수의 ASC다."),
				HitContext.GetInstigatorAbilitySystemComponent() ==
					Rig.Holder->GetPDAbilitySystemComponent());
		}

		FPDFireShotBatchStruct OtherWeapon = Rig.MakeBatch(3, 1, Target);
		OtherWeapon.SourceObject = Target;
		FireAction->ProcessShotBatch(OtherWeapon);
		FPDFireShotBatchStruct OtherSpec = Rig.MakeBatch(3, 1, Target);
		OtherSpec.AbilityHandle = FGameplayAbilitySpecHandle();
		FireAction->ProcessShotBatch(OtherSpec);
		TestEqual(TEXT("다른 무기나 다른 Spec의 묶음은 버린다."),
			Magazine->GetCurrentMagazineAmmo(), 28);

		// 핑이 한계를 넘으면 쏜 것은 인정하고 명중만 인정하지 않는다.
		APlayerState* ShooterState = Rig.World->SpawnActor<APlayerState>();
		if (TestNotNull(TEXT("사수의 PlayerState를 스폰한다."), ShooterState))
		{
			Rig.Holder->SetPlayerState(ShooterState);
			ShooterState->ExactPing = FireAction->MaxAcceptedPingMilliseconds + 50.0f;
			FireAction->ProcessShotBatch(Rig.MakeBatch(3, 1, Target));
			TestEqual(TEXT("지연 한계를 넘어도 탄약은 쓴다."),
				Magazine->GetCurrentMagazineAmmo(), 27);
			TestEqual(TEXT("지연 한계를 넘으면 명중을 인정하지 않는다."),
				TargetAbilitySystem->GetTagCount(HitMarkTag), 2);

			ShooterState->ExactPing = FireAction->MaxAcceptedPingMilliseconds - 50.0f;
			FireAction->ProcessShotBatch(Rig.MakeBatch(4, 1, Target));
			TestEqual(TEXT("한계 안이면 명중을 인정한다."),
				TargetAbilitySystem->GetTagCount(HitMarkTag), 3);
			Rig.Holder->SetPlayerState(nullptr);
		}

		// 서버만 아는 무력화는 서버가 우선이다. 막힌 동안 도착한 발은 없었던 것이다.
		UPDAbilitySystemComponent* ShooterAbilitySystem =
			Rig.Holder->GetPDAbilitySystemComponent();
		const FGameplayTagContainer ActionTags(TAG_PD_Ability_Action);
		ShooterAbilitySystem->BlockAbilitiesWithTags(ActionTags);
		FireAction->ProcessShotBatch(Rig.MakeBatch(5, 1, Target));
		TestEqual(TEXT("서버에서 막힌 발은 탄약을 쓰지 않는다."),
			Magazine->GetCurrentMagazineAmmo(), 26);
		TestEqual(TEXT("서버에서 막힌 발은 명중을 적용하지 않는다."),
			TargetAbilitySystem->GetTagCount(HitMarkTag), 3);
		ShooterAbilitySystem->UnBlockAbilitiesWithTags(ActionTags);

		// 탄약보다 많은 발이 오면 남은 탄약까지만 결과를 준다. 넘친 4발은 탄약
		// 소비가 실패했다는 경고를 남긴다.
		AddExpectedMessagePlain(
			TEXT("탄창이 비어 있습니다."),
			ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains,
			4);
		FireAction->ProcessShotBatch(Rig.MakeBatch(6, 30, Target));
		TestEqual(TEXT("탄창을 넘는 발은 무효다."), Magazine->GetCurrentMagazineAmmo(), 0);
		TestEqual(TEXT("무효인 발은 명중을 적용하지 않는다."),
			TargetAbilitySystem->GetTagCount(HitMarkTag), 29);
	}

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionAmmoPredictionTest,
	"PADO.Item.Weapon.FireAction.AmmoPrediction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionAmmoPredictionTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("탄약 예측 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	APDWorldItemActor* Weapon = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("무기를 스폰한다."), Weapon) &&
		TestTrue(TEXT("30발 무기를 초기화한다."), Weapon->InitializeItem(
			MakeFireItemDefinition(Weapon, 30, EPDFireMode::Automatic, 0.1f))))
	{
		UPDWeaponMagazineComponent* Magazine = Weapon->GetMagazineComponent();

		// 같은 컴포넌트를 역할만 바꿔 서버와 소유 클라이언트 양쪽에서 본다.
		// 복제로 도착하는 값(탄약, 처리 기록)은 서버 역할일 때 바꾼다.
		auto AsServer = [Weapon]() { Weapon->SetRole(ROLE_Authority); };
		auto AsOwner = [Weapon]() { Weapon->SetRole(ROLE_AutonomousProxy); };
		// Spec을 만들면 새 Handle이 발급된다. 줍기마다 다른 Spec이 생기는 것과 같다.
		auto MakeSpecHandle = []()
		{
			return FGameplayAbilitySpec(UPDGA_FireAction::StaticClass()).Handle;
		};
		const FGameplayAbilitySpecHandle FirstSpec = MakeSpecHandle();
		const FGameplayAbilitySpecHandle OtherOwnerSpec = MakeSpecHandle();
		const FGameplayAbilitySpecHandle NextSpec = MakeSpecHandle();

		AsOwner();
		Magazine->BeginLocalShotSession(FirstSpec, 0);
		for (int32 ShotIndex = 1; ShotIndex <= 3; ++ShotIndex)
		{
			Magazine->RecordLocalShot(FirstSpec, ShotIndex);
		}
		TestEqual(TEXT("서버가 처리하기 전의 발만큼 빼고 본다."),
			Magazine->GetCurrentMagazineAmmo(), 27);

		AsServer();
		TestTrue(TEXT("서버가 첫 발을 처리한다."), Magazine->TryConsumeRound());
		TestTrue(TEXT("서버가 둘째 발을 처리한다."), Magazine->TryConsumeRound());
		Magazine->RecordProcessedShot(FirstSpec, 2);
		TestEqual(TEXT("서버는 실제 탄약을 본다."), Magazine->GetCurrentMagazineAmmo(), 28);
		AsOwner();
		TestEqual(TEXT("처리된 발은 서버 탄약에 이미 들어 있다."),
			Magazine->GetCurrentMagazineAmmo(), 27);

		// 서버가 무효로 한 발도 처리한 발이다. 탄약이 줄지 않았으므로 서버 값에 맞춰진다.
		AsServer();
		Magazine->RecordProcessedShot(FirstSpec, 3);
		AsOwner();
		TestEqual(TEXT("무효가 된 발은 서버 값으로 수렴한다."),
			Magazine->GetCurrentMagazineAmmo(), 28);
		TestEqual(TEXT("미처리 발이 남지 않는다."), Magazine->GetUnprocessedLocalShotCount(), 0);

		// 재장전을 요청하면 서버의 답이 올 때까지 쏘지 않는다.
		TestTrue(TEXT("탄창이 차 있지 않으면 재장전을 요청할 수 있다."),
			Magazine->CanRequestReload());
		Magazine->MarkReloadRequested();
		TestFalse(TEXT("요청한 뒤에는 쏘지 않는다."),
			Magazine->CanConsumeRoundWithReplicatedState());
		TestFalse(TEXT("요청을 겹쳐 보내지 않는다."), Magazine->CanRequestReload());
		Magazine->ClearReloadRequest();
		TestTrue(TEXT("답이 오면 다시 쏜다."), Magazine->CanConsumeRoundWithReplicatedState());

		Magazine->EndLocalShotSession(FirstSpec);
		TestEqual(TEXT("무기를 놓으면 복제된 탄약을 그대로 본다."),
			Magazine->GetCurrentMagazineAmmo(), 28);

		// 다른 줍기(다른 Spec)의 처리 기록은 이번 발과 섞이지 않는다.
		AsServer();
		Magazine->RecordProcessedShot(OtherOwnerSpec, 57);
		AsOwner();
		Magazine->BeginLocalShotSession(NextSpec, 0);
		Magazine->RecordLocalShot(NextSpec, 1);
		TestEqual(TEXT("다른 Spec의 처리 기록은 이번 발을 처리한 것으로 보지 않는다."),
			Magazine->GetCurrentMagazineAmmo(), 27);

		Magazine->RecordLocalShot(NextSpec, 28);
		TestEqual(TEXT("예측 탄약이 바닥나면 0이다."), Magazine->GetCurrentMagazineAmmo(), 0);
		TestFalse(TEXT("예측 탄약이 없으면 쏘지 않는다."),
			Magazine->CanConsumeRoundWithReplicatedState());
		Magazine->EndLocalShotSession(NextSpec);

		AsServer();
		Magazine->RecordLocalShot(NextSpec, 5);
		TestEqual(TEXT("서버는 로컬 발을 빼지 않는다."), Magazine->GetCurrentMagazineAmmo(), 28);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionExecutionScopeTest,
	"PADO.GAS.Fragment.ExecutionScope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionExecutionScopeTest::RunTest(const FString& Parameters)
{
	UPDExecuteGameplayCueFragment* Cue =
		NewObject<UPDExecuteGameplayCueFragment>(GetTransientPackage());
	UPDConsumeMagazineAmmoFragment* Ammo =
		NewObject<UPDConsumeMagazineAmmoFragment>(GetTransientPackage());

	FPDActionExecutionContext Context;
	Context.ExecutionScope = EPDActionExecutionScope::PresentationOnly;
	TestTrue(TEXT("연출 전용 실행은 Cue를 돌린다."), Context.AllowsFragment(*Cue));
	TestFalse(TEXT("연출 전용 실행은 탄약을 쓰지 않는다."), Context.AllowsFragment(*Ammo));
	TestTrue(TEXT("연출 전용 실행은 권한 없이도 재생한다."), Context.CanPlayPresentation());

	Context.ExecutionScope = EPDActionExecutionScope::ResultsOnly;
	TestFalse(TEXT("결과 전용 실행은 Cue를 돌리지 않는다."), Context.AllowsFragment(*Cue));
	TestTrue(TEXT("결과 전용 실행은 탄약을 쓴다."), Context.AllowsFragment(*Ammo));

	Context.ExecutionScope = EPDActionExecutionScope::Predicting;
	TestFalse(TEXT("예측을 켜지 않은 Cue는 예측 실행에서 돌리지 않는다."),
		Context.AllowsFragment(*Cue));
	Cue->bPredictOnOwningClient = true;
	TestTrue(TEXT("예측을 켠 Cue는 예측 실행에서 돌린다."), Context.AllowsFragment(*Cue));
	TestFalse(TEXT("예측 실행은 탄약을 쓰지 않는다."), Context.AllowsFragment(*Ammo));

	Context.ExecutionScope = EPDActionExecutionScope::Authority;
	TestTrue(TEXT("서버 실행은 Cue를 돌린다."), Context.AllowsFragment(*Cue));
	TestTrue(TEXT("서버 실행은 탄약을 쓴다."), Context.AllowsFragment(*Ammo));
	TestFalse(TEXT("권한이 없으면 서버 실행 문맥으로 재생하지 않는다."),
		Context.CanPlayPresentation());

	// 첫 발과 그 뒤 N발마다다. 발 번호가 없는 실행은 매번이다.
	Cue->PlayEveryNthShot = 3;
	TestTrue(TEXT("첫 발에 재생한다."), Cue->ShouldPlayForShot(1));
	TestFalse(TEXT("둘째 발은 건너뛴다."), Cue->ShouldPlayForShot(2));
	TestFalse(TEXT("셋째 발은 건너뛴다."), Cue->ShouldPlayForShot(3));
	TestTrue(TEXT("넷째 발에 재생한다."), Cue->ShouldPlayForShot(4));
	TestTrue(TEXT("발 번호가 없으면 재생한다."), Cue->ShouldPlayForShot(INDEX_NONE));
	Cue->PlayEveryNthShot = 1;
	TestTrue(TEXT("1이면 매 발이다."), Cue->ShouldPlayForShot(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFireActionLifecycleTest,
	"PADO.Item.Weapon.FireAction.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;

	FFireRig Rig;
	if (TestTrue(
		TEXT("자동 무기를 든다."),
		Rig.SetUp([](UObject* Outer)
		{
			return MakeFireItemDefinition(Outer, 30, EPDFireMode::Automatic, 0.1f);
		})))
	{
		UPDAbilitySystemComponent* AbilitySystem =
			Rig.Holder->GetPDAbilitySystemComponent();
		UPDGA_FireAction* FireAction = Rig.FindFireAction();
		TestTrue(TEXT("무기를 들면 활성화된다."), FireAction && FireAction->IsActive());

		// 다른 Ability의 Cancel로 끝나면 다시 들기 전까지 쏠 수 없다.
		AbilitySystem->CancelAbilityHandle(Rig.GetAbilityHandle());
		TestTrue(TEXT("Cancel로는 끝나지 않는다."), FireAction && FireAction->IsActive());

		TestTrue(TEXT("무기를 놓는다."),
			Rig.HeldItems->DropHeldItem(FTransform::Identity));
		TestFalse(TEXT("무기를 놓으면 끝난다."), FireAction && FireAction->IsActive());

		// 막힌 상태로 들어도 활성화는 된다. 막힘은 발마다 본다.
		const FGameplayTagContainer ActionTags(TAG_PD_Ability_Action);
		AbilitySystem->BlockAbilitiesWithTags(ActionTags);
		TestTrue(TEXT("막힌 상태에서 무기를 다시 든다."), Rig.HeldItems->TryPickUp(Rig.Weapon));
		UPDGA_FireAction* ReequippedAction = Rig.FindFireAction();
		TestTrue(TEXT("막힌 상태로 들어도 활성화된다."),
			ReequippedAction && ReequippedAction->IsActive());

		Rig.HeldItems->PressHeldItemUse();
		TestEqual(TEXT("막힌 동안에는 쏘지 않는다."), Rig.ShotCount, 0);
		AbilitySystem->UnBlockAbilitiesWithTags(ActionTags);
		AdvanceFrames(Rig.World, Frame60, 10);
		TestTrue(TEXT("풀리면 누르고 있던 사격이 시작된다."), Rig.ShotCount > 0);
		Rig.HeldItems->ReleaseHeldItemUse();
	}
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDCharacterAbilitySystemPossessionTest,
	"PADO.Character.AbilitySystem.Possession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCharacterAbilitySystemPossessionTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("빙의 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Character = TestWorld->SpawnActor<ATPSCharacterBase>();
	APDPlayerState* PlayerState =
		PDCharacterTestUtils::SpawnPlayerState(TestWorld);
	APlayerController* Controller = TestWorld->SpawnActor<APlayerController>();
	if (TestNotNull(TEXT("캐릭터를 스폰한다."), Character) &&
		TestNotNull(TEXT("PlayerState를 스폰한다."), PlayerState) &&
		TestNotNull(TEXT("컨트롤러를 스폰한다."), Controller))
	{
		// 게임에서는 GameMode가 컨트롤러의 PlayerState를 만든다. 빙의하면
		// 엔진이 이 PlayerState를 몸에 넘기고, 캐릭터가 그 ASC에 연결된다.
		Controller->PlayerState = PlayerState;
		PlayerState->SetOwner(Controller);
		Controller->Possess(Character);

		UPDAbilitySystemComponent* AbilitySystem =
			PlayerState->GetPDAbilitySystemComponent();
		TestTrue(TEXT("캐릭터는 PlayerState의 ASC를 쓴다."),
			Character->GetAbilitySystemComponent() == AbilitySystem);
		TestNull(TEXT("캐릭터에는 따로 ASC가 없다."),
			Character->FindComponentByClass<UAbilitySystemComponent>());
		TestTrue(TEXT("ASC의 주체는 PlayerState다."),
			AbilitySystem->GetOwnerActor() == PlayerState);
		TestTrue(TEXT("ASC의 아바타는 캐릭터다."),
			AbilitySystem->GetAvatarActor() == Character);
		TestTrue(TEXT("PlayerState의 Owner 체인으로 컨트롤러를 찾는다."),
			AbilitySystem->AbilityActorInfo->PlayerController.Get() == Controller);

		bool bFoundMoveSpeed = false;
		const float MoveSpeed = AbilitySystem->GetGameplayAttributeValue(
			UPDMovementAttributeSet::GetMoveSpeedAttribute(),
			bFoundMoveSpeed);
		TestTrue(TEXT("이동 속도 Attribute는 PlayerState에 있다."), bFoundMoveSpeed);
		TestEqual(TEXT("빙의 직후 이동 속도가 무브먼트에 반영된다."),
			Character->GetTPSMovement()->GetExternalSpeedScale(),
			MoveSpeed / UPDMovementAttributeSet::DefaultMoveSpeed,
			0.001f);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDCharacterAbilitySystemUnexpectedPlayerStateTest,
	"PADO.Character.AbilitySystem.UnexpectedPlayerState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCharacterAbilitySystemUnexpectedPlayerStateTest::RunTest(
	const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("PlayerState 설정 오류 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Character = TestWorld->SpawnActor<ATPSCharacterBase>();
	APlayerState* PlayerState = TestWorld->SpawnActor<APlayerState>();
	APlayerController* Controller = TestWorld->SpawnActor<APlayerController>();
	if (TestNotNull(TEXT("캐릭터를 스폰한다."), Character) &&
		TestNotNull(TEXT("PlayerState를 스폰한다."), PlayerState) &&
		TestNotNull(TEXT("컨트롤러를 스폰한다."), Controller))
	{
		// 빙의는 PossessedBy와 PawnClientRestart 두 경계를 지난다. 설정 오류는
		// 경계마다 반복되지만 한 번만 알린다.
		AddExpectedMessagePlain(
			TEXT("is not an APDPlayerState"),
			ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains,
			1);

		const float DefaultScale =
			Character->GetTPSMovement()->GetExternalSpeedScale();
		Controller->PlayerState = PlayerState;
		PlayerState->SetOwner(Controller);
		Controller->Possess(Character);

		TestNull(TEXT("GameMode 설정이 틀리면 연결할 ASC가 없다."),
			Character->GetAbilitySystemComponent());
		TestEqual(TEXT("ASC가 없어도 이동 속도는 무브먼트 기본값을 유지한다."),
			Character->GetTPSMovement()->GetExternalSpeedScale(),
			DefaultScale,
			0.001f);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDCharacterAbilitySystemAvatarHandOffTest,
	"PADO.Character.AbilitySystem.AvatarHandOff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCharacterAbilitySystemAvatarHandOffTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("몸 교체 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* FirstBody =
		PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	ATPSCharacterBase* SecondBody = TestWorld->SpawnActor<ATPSCharacterBase>(
		FVector(300.0f, 0.0f, 0.0f),
		FRotator::ZeroRotator);
	APDPlayerState* PlayerState =
		FirstBody ? FirstBody->GetPlayerState<APDPlayerState>() : nullptr;
	if (TestNotNull(TEXT("첫 번째 몸을 스폰한다."), FirstBody) &&
		TestNotNull(TEXT("두 번째 몸을 스폰한다."), SecondBody) &&
		TestNotNull(TEXT("첫 번째 몸에 PlayerState가 있다."), PlayerState))
	{
		UPDAbilitySystemComponent* AbilitySystem =
			PlayerState->GetPDAbilitySystemComponent();
		const float BaseSpeed = AbilitySystem->GetNumericAttribute(
			UPDMovementAttributeSet::GetMoveSpeedAttribute());

		// 리스폰처럼 같은 PlayerState에 새 몸이 연결된다. 클라이언트에서는
		// 이전 몸의 파괴보다 새 몸이 먼저 도착할 수 있다.
		SecondBody->SetPlayerState(PlayerState);
		SecondBody->InitializeAbilitySystem(AbilitySystem, PlayerState);

		TestTrue(TEXT("아바타가 새 몸으로 넘어간다."),
			AbilitySystem->GetAvatarActor() == SecondBody);
		TestTrue(TEXT("새 몸은 같은 ASC를 쓴다."),
			SecondBody->GetAbilitySystemComponent() == AbilitySystem);
		TestNull(TEXT("이전 몸은 ASC 연결을 잃는다."),
			FirstBody->GetAbilitySystemComponent());

		UPDGE_MoveSpeedMultiplier* SlowEffect =
			NewObject<UPDGE_MoveSpeedMultiplier>(GetTransientPackage());
		FGameplayEffectSpec SlowSpec(
			SlowEffect,
			AbilitySystem->MakeEffectContext(),
			1.0f);
		SlowSpec.SetSetByCallerMagnitude(TAG_PD_Data_MoveSpeed_Multiplier, 0.5f);
		AbilitySystem->ApplyGameplayEffectSpecToSelf(SlowSpec);

		TestEqual(TEXT("바뀐 이동 속도는 새 몸에 반영된다."),
			SecondBody->GetTPSMovement()->GetExternalSpeedScale(),
			BaseSpeed * 0.5f / UPDMovementAttributeSet::DefaultMoveSpeed,
			0.001f);
		TestEqual(TEXT("이전 몸은 더 이상 이동 속도를 받지 않는다."),
			FirstBody->GetTPSMovement()->GetExternalSpeedScale(),
			BaseSpeed / UPDMovementAttributeSet::DefaultMoveSpeed,
			0.001f);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDCharacterAbilitySystemAvatarEndPlayTest,
	"PADO.Character.AbilitySystem.AvatarEndPlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDCharacterAbilitySystemAvatarEndPlayTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("몸 파괴 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder =
		PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	APDWorldItemActor* Weapon = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("Holder를 스폰한다."), Holder) &&
		TestNotNull(TEXT("Weapon을 스폰한다."), Weapon) &&
		TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder)) &&
		TestTrue(TEXT("Weapon을 초기화한다."),
			Weapon->InitializeItem(MakeMagazineItemDefinition(Weapon, 5, false))))
	{
		// 몸의 EndPlay는 BeginPlay를 거친 액터에서만 돈다.
		Holder->DispatchBeginPlay();
		Weapon->DispatchBeginPlay();

		UPDAbilitySystemComponent* AbilitySystem =
			Holder->GetPDAbilitySystemComponent();
		APlayerState* PlayerState = Holder->GetPlayerState();
		TestTrue(TEXT("무기를 줍는다."),
			Holder->GetHeldItemComponent()->TryPickUp(Weapon));
		const FGameplayAbilitySpecHandle WeaponAbility =
			Weapon->GetAbilitySourceComponent()->GetGrantedAbilityHandle();
		TestNotNull(TEXT("무기 Ability가 PlayerState의 ASC에 부여된다."),
			AbilitySystem->FindAbilitySpecFromHandle(WeaponAbility));

		// 몸이 살아 있을 때 만든 문맥이다. 몸이 사라진 뒤에도 주체가 남아야 한다.
		const FGameplayEffectContextHandle EffectContext =
			AbilitySystem->MakeEffectContext();

		Holder->Destroy();

		TestNull(TEXT("몸이 사라지면 들고 있던 무기의 Ability를 회수한다."),
			AbilitySystem->FindAbilitySpecFromHandle(WeaponAbility));
		TestTrue(TEXT("무기는 다시 월드 아이템이 된다."),
			Weapon->GetItemState() == EPDWorldItemState::World);
		TestNull(TEXT("몸이 사라지면 아바타가 없다."),
			AbilitySystem->GetAvatarActor());
		// 파괴된 액터를 가리키는 약참조도 null을 돌려준다. 몸이 연결을 직접
		// 풀었다면 참조가 파괴된 몸을 가리킨 채 남지 않는다.
		TestFalse(TEXT("몸이 EndPlay에서 아바타 연결을 직접 푼다."),
			AbilitySystem->AbilityActorInfo->AvatarActor.IsStale());
		TestTrue(TEXT("ASC의 주체는 그대로 PlayerState다."),
			AbilitySystem->GetOwnerActor() == PlayerState);
		TestTrue(TEXT("몸이 사라져도 문맥의 주체는 남는다."),
			EffectContext.GetInstigator() == PlayerState);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInteractionReachTest,
	"PADO.Interaction.Reach.MeasuredToSurface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInteractionReachTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	// 상호작용 대상 호출은 인터페이스 이벤트(ProcessEvent)라서, 액터 초기화를
	// 마친 World에서만 실행된다.
	UWorld* TestWorld = CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("손 닿는 거리 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder =
		PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	APDWorldItemActor* Large = TestWorld->SpawnActor<APDWorldItemActor>();
	if (TestNotNull(TEXT("Holder를 스폰한다."), Holder) &&
		TestNotNull(TEXT("큰 대상을 스폰한다."), Large))
	{
		UPDInteractionComponent* Interaction = Holder->GetInteractionComponent();
		const float Reach = Interaction->GetInteractionReach();

		// 중심은 손 닿는 거리 밖이지만 표면은 안쪽인 큰 대상이다. 차량처럼 큰
		// 대상은 문 앞에 서도 중심이 멀다.
		UPDItemDefinition* LargeDefinition =
			MakeMagazineItemDefinition(Large, 5, false);
		LargeDefinition->Presentation.CollisionRadius = Reach;
		TestTrue(TEXT("큰 대상을 초기화한다."), Large->InitializeItem(LargeDefinition));
		Large->DispatchBeginPlay();
		Large->SetActorLocation(
			Holder->GetActorLocation() + FVector(Reach * 1.5f, 0.0f, 0.0f));

		TestTrue(TEXT("중심은 손 닿는 거리 밖이다."),
			FVector::Dist(Holder->GetActorLocation(), Large->GetActorLocation()) >
				Reach);
		TestEqual(TEXT("거리는 대상 표면까지 잰다."),
			Interaction->GetDistanceToTarget(Large),
			Reach * 0.5f,
			1.0f);

		AActor* Target = nullptr;
		UPrimitiveComponent* AimedComponent = nullptr;
		TestTrue(TEXT("표면이 손 닿는 거리 안이면 고른다."),
			Interaction->FindInteractionTarget(Target, AimedComponent) &&
				Target == Large);

		Large->SetActorLocation(
			Holder->GetActorLocation() + FVector(Reach * 2.5f, 0.0f, 0.0f));
		TestFalse(TEXT("표면이 손 닿는 거리 밖이면 고르지 않는다."),
			Interaction->FindInteractionTarget(Target, AimedComponent));
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDInteractionServerStateTest,
	"PADO.Interaction.Server.WorldItemAccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDInteractionServerStateTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	// 상호작용 대상 호출은 인터페이스 이벤트(ProcessEvent)라서, 액터 초기화를
	// 마친 World에서만 실행된다.
	UWorld* TestWorld = CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("서버 확정 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	ATPSCharacterBase* Holder =
		PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld);
	UPDItemDefinition* WeaponDefinition = MakeMagazineItemDefinition(TestWorld, 5, false);
	APDWorldItemActor* Far = TestWorld->SpawnActor<APDWorldItemActor>();
	APDWorldItemActor* Second = TestWorld->SpawnActor<APDWorldItemActor>();
	AActor* Plain = TestWorld->SpawnActor<AActor>();
	if (TestNotNull(TEXT("Holder를 스폰한다."), Holder) &&
		TestNotNull(TEXT("멀리 둘 아이템을 스폰한다."), Far) &&
		TestNotNull(TEXT("두 번째 아이템을 스폰한다."), Second) &&
		TestNotNull(TEXT("상호작용 대상이 아닌 액터를 스폰한다."), Plain) &&
		TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder)) &&
		TestTrue(TEXT("인벤토리에 아이템 카탈로그를 준다."),
			PDCharacterTestUtils::GiveItemCatalog(Holder, { WeaponDefinition })) &&
		TestTrue(TEXT("멀리 둘 아이템을 초기화한다."), Far->InitializeItem(WeaponDefinition)) &&
		TestTrue(TEXT("두 번째 아이템을 초기화한다."), Second->InitializeItem(WeaponDefinition)))
	{
		Far->DispatchBeginPlay();
		Second->DispatchBeginPlay();
		UPDInteractionComponent* Interaction = Holder->GetInteractionComponent();
		UPDHeldItemComponent* HeldItems = Holder->GetHeldItemComponent();

		TestFalse(TEXT("대상이 없으면 거부한다."),
			Interaction->InteractWithTarget(nullptr, nullptr));
		TestFalse(TEXT("상호작용 대상이 아니면 거부한다."),
			Interaction->InteractWithTarget(Plain, nullptr));

		// 서버에 대상을 직접 지정해도 기존 손 닿는 거리 밖이면 획득하지 못한다.
		Far->SetActorLocation(
			Holder->GetActorLocation() +
			FVector(Interaction->GetInteractionReach() * 4.0f, 0.0f, 0.0f));
		TestFalse(TEXT("서버는 거리 밖의 아이템 획득을 거부한다."),
			Interaction->InteractWithTarget(Far, nullptr));
		TestNull(TEXT("거부된 요청은 손의 아이템을 바꾸지 않는다."), HeldItems->GetHeldItem());
		TestTrue(TEXT("거리 밖의 아이템은 바닥에 남는다."), Far->CanBePickedUp());

		Far->SetActorLocation(Holder->GetActorLocation() + FVector(100.0f, 0.0f, -76.0f));
		TestTrue(TEXT("같은 아이템이 거리 안에 오면 획득한다."),
			Interaction->InteractWithTarget(Far, nullptr));
		TestTrue(TEXT("요청한 아이템을 든다."), HeldItems->GetHeldItem() == Far);

		// 이미 손에 든 아이템은 바닥 상태가 아니라서 거부한다. 먼저 도착한 요청이
		// 선점한 대상도 같은 경로로 거부된다.
		TestFalse(TEXT("서버는 대상의 상태로 거부한다."),
			Interaction->InteractWithTarget(Far, nullptr));
		TestTrue(TEXT("거부해도 든 아이템은 그대로다."), HeldItems->GetHeldItem() == Far);

		// 손이 차 있어도 두 번째 무기는 빈 장착칸으로 간다. 손의 무기는 그대로다.
		TestTrue(TEXT("손이 차 있으면 빈 장착칸에 넣는다."),
			Interaction->InteractWithTarget(Second, nullptr));
		TestTrue(TEXT("손의 무기는 그대로다."), HeldItems->GetHeldItem() == Far);
	}

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDWorldItemObstructionTest,
	"PADO.Interaction.WorldItem.Obstruction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDWorldItemObstructionTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = CreateInitializedTestWorld(WorldContext);
	if (!TestNotNull(TEXT("벽 차단 검증용 World를 만든다."), World))
	{
		return false;
	}

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	APDWorldItemActor* Blocked = World->SpawnActor<APDWorldItemActor>();
	APDWorldItemActor* Visible = World->SpawnActor<APDWorldItemActor>();
	UPDItemDefinition* Definition = MakeMagazineItemDefinition(World, 5, false);
	if (!TestNotNull(TEXT("줍는 몸을 스폰한다."), Holder) ||
		!TestNotNull(TEXT("벽 뒤 아이템을 스폰한다."), Blocked) ||
		!TestNotNull(TEXT("다른 방향의 아이템을 스폰한다."), Visible) ||
		!TestTrue(TEXT("손 소켓을 구성한다."), ConfigureHolderSocket(Holder)) ||
		!TestTrue(TEXT("카탈로그를 연결한다."), PDCharacterTestUtils::GiveItemCatalog(Holder, { Definition })) ||
		!TestTrue(TEXT("벽 뒤 아이템을 초기화한다."), Blocked->InitializeItem(Definition)) ||
		!TestTrue(TEXT("다른 방향의 아이템을 초기화한다."), Visible->InitializeItem(Definition)))
	{
		DestroyTestWorld(World);
		return false;
	}
	Blocked->DispatchBeginPlay();
	Visible->DispatchBeginPlay();
	Blocked->SetActorLocation(Holder->GetActorLocation() + FVector(120.0f, 0.0f, -76.0f));
	Visible->SetActorLocation(Holder->GetActorLocation() + FVector(0.0f, 180.0f, -76.0f));

	auto MakeObstacle = [World](const FVector& Location, const FVector& Extent)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		if (Actor)
		{
			UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
			Actor->SetRootComponent(Box);
			Box->SetBoxExtent(Extent);
			Box->SetCollisionProfileName(TEXT("BlockAll"));
			Box->RegisterComponent();
			Actor->SetActorLocation(Location);
		}
		return Actor;
	};
	AActor* Wall = MakeObstacle(Holder->GetActorLocation() + FVector(60.0f, 0.0f, 0.0f),
		FVector(10.0f, 45.0f, 300.0f));
	AActor* Floor = MakeObstacle(Holder->GetActorLocation() + FVector(0.0f, 0.0f, -108.0f),
		FVector(1000.0f, 1000.0f, 10.0f));
	if (!TestNotNull(TEXT("시야를 막는 벽을 만든다."), Wall) ||
		!TestNotNull(TEXT("바닥을 만든다."), Floor))
	{
		DestroyTestWorld(World);
		return false;
	}

	UPDInteractionComponent* Interaction = Holder->GetInteractionComponent();
	UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Holder);
	FPDInteractionContextStruct Context;
	Context.Instigator = Holder;
	const FPDItemInstance Before = Blocked->GetItemInstance();
	const int32 RevisionBefore = Inventory->GetRevision();
	TestTrue(TEXT("벽 뒤 아이템도 거리 자체는 안쪽이다."),
		Interaction->GetDistanceToTarget(Blocked) < Interaction->GetInteractionReach());
	TestTrue(TEXT("가려진 아이템이 다른 후보보다 가깝다."),
		Interaction->GetDistanceToTarget(Blocked) < Interaction->GetDistanceToTarget(Visible));
	TestFalse(TEXT("벽 뒤 아이템은 상호작용 후보에서 빠진다."),
		IPDInteractable::Execute_CanInteract(Blocked, Context));
	TestTrue(TEXT("바닥에 놓인 가려지지 않은 아이템은 접근할 수 있다."),
		IPDInteractable::Execute_CanInteract(Visible, Context));

	AActor* Found = nullptr;
	UPrimitiveComponent* AimedComponent = nullptr;
	TestTrue(TEXT("가려진 가까운 후보를 건너뛰고 정상 후보를 고른다."),
		Interaction->FindInteractionTarget(Found, AimedComponent) && Found == Visible);
	TestFalse(TEXT("서버에 벽 뒤 아이템을 직접 지정해도 거부한다."),
		Interaction->InteractWithTarget(Blocked, Cast<UPrimitiveComponent>(Visible->GetRootComponent())));
	TestFalse(TEXT("아이템 직접 상호작용도 벽 차단을 우회하지 못한다."),
		IPDInteractable::Execute_Interact(Blocked, Context));
	TestEqual(TEXT("거부된 요청은 인벤토리를 바꾸지 않는다."), Inventory->GetRevision(), RevisionBefore);
	TestTrue(TEXT("거부된 아이템의 ID·수량·잔탄은 보존된다."), Blocked->GetItemInstance() == Before);
	TestTrue(TEXT("거부된 아이템은 바닥에 남는다."), Blocked->CanBePickedUp());

	Visible->SetActorLocation(Holder->GetActorLocation() + FVector(0.0f, 1000.0f, -76.0f));
	TestFalse(TEXT("거리 안의 후보가 벽 뒤에만 있으면 선택하지 않는다."),
		Interaction->FindInteractionTarget(Found, AimedComponent));
	TestNull(TEXT("선택 실패는 이전 대상을 남기지 않는다."), Found);

	Wall->SetActorLocation(Holder->GetActorLocation() + FVector(500.0f, 500.0f, 0.0f));
	TestTrue(TEXT("벽을 치우면 같은 아이템을 선택한다."),
		Interaction->FindInteractionTarget(Found, AimedComponent) && Found == Blocked);
	TestTrue(TEXT("벽을 치우면 같은 아이템을 획득한다."),
		Interaction->InteractWithTarget(Blocked, nullptr));
	TestTrue(TEXT("정상 요청은 실제로 손에 아이템을 넣는다."),
		Holder->GetHeldItemComponent()->GetHeldItem() == Blocked);

	DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAmmoDamageValidationTest,
	"PADO.Item.Weapon.AmmoDamage.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAmmoDamageValidationTest::RunTest(const FString& Parameters)
{
	UPDItemAmmoTrait* Ammo = NewObject<UPDItemAmmoTrait>();
	Ammo->Caliber = PDFireActionTests::TAG_DamageAmmo_Caliber;
	FString Error;
	TestTrue(TEXT("기존 탄약은 기본 배율 1로 유효하다."), Ammo->Validate(Error));
	Ammo->DamageMultiplier = 2.0f;
	TestTrue(TEXT("고급탄 배율 2는 유효하다."), Ammo->Validate(Error));
	for (float Invalid : { 0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
	{
		Ammo->DamageMultiplier = Invalid;
		TestFalse(TEXT("0, 음수, 무한대, NaN 배율은 거부한다."), Ammo->Validate(Error));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAmmoDamageFireTest,
	"PADO.Item.Weapon.AmmoDamage.ServerFireAndReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAmmoDamageFireTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	for (float BaseDamage : { 20.0f, 30.0f })
	{
		FFireRig Rig;
		if (!TestTrue(TEXT("기본 피해가 다른 무기를 준비한다."), Rig.SetUp([BaseDamage](UObject* Outer)
		{
			UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 12, EPDFireMode::SemiAutomatic, 0.2f);
			UPDItemMagazineTrait* Magazine = const_cast<UPDItemMagazineTrait*>(Weapon->FindTrait<UPDItemMagazineTrait>());
			Magazine->Caliber = TAG_DamageAmmo_Caliber;
			Magazine->StartingAmmoItemId = TAG_DamageAmmo_Basic;
			UPDApplyGameplayEffectFragment* Damage = NewObject<UPDApplyGameplayEffectFragment>(Weapon->UseAction);
			Damage->EffectRecipe.EffectClass = UPDGE_Damage::StaticClass();
			FPDSetByCallerValueStruct& Value = Damage->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
			Value.DataTag = TAG_PD_Data_Damage;
			Value.Magnitude = BaseDamage;
			FPDActionHookStruct Hit;
			Hit.HookTag = TAG_PD_ActionHook_OnExecute;
			Hit.Fragments.Add(Damage);
			Weapon->UseAction->ActionHooks.Add(MoveTemp(Hit));
			return Weapon;
		})))
		{
			Rig.TearDown();
			continue;
		}

		auto MakeAmmo = [](FGameplayTag Id, float Multiplier)
		{
			UPDItemDefinition* Ammo = NewObject<UPDItemDefinition>();
			Ammo->ItemId = Id;
			Ammo->MaxStackSize = 60;
			Ammo->Weight = 0.01f;
			Ammo->Presentation.StaticMesh = NewObject<UStaticMesh>(Ammo);
			UPDItemAmmoTrait* Trait = NewObject<UPDItemAmmoTrait>(Ammo);
			Trait->Caliber = TAG_DamageAmmo_Caliber;
			Trait->DamageMultiplier = Multiplier;
			Ammo->Traits.Add(Trait);
			return Ammo;
		};
		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		FString Error;
		const UPDItemDefinition* WeaponDefinition = Rig.Weapon->GetItemDefinition();
		TestTrue(TEXT("무기와 기본탄·고급탄 카탈로그를 만든다."), Catalog->Initialize(
			{ const_cast<UPDItemDefinition*>(WeaponDefinition), MakeAmmo(TAG_DamageAmmo_Basic, 1.0f), MakeAmmo(TAG_DamageAmmo_Advanced, 2.0f) }, Error));
		UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Rig.Holder);
		ATPSCharacterBase* Target = PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, FVector(300, 0, 0));
		UPDGA_FireAction* Fire = Rig.FindFireAction();
		if (TestNotNull(TEXT("사수 인벤토리가 있다."), Inventory) &&
			TestNotNull(TEXT("피해를 받을 플레이어를 만든다."), Target) &&
			TestNotNull(TEXT("서버 사격 Ability가 있다."), Fire))
		{
			Inventory->SetCatalogOverride(Catalog);
			Fire->ProcessShotBatch(Rig.MakeBatch(1, 1, Target));
			TestEqual(TEXT("기본탄은 무기의 기본 피해를 준다."), Target->GetPDAbilitySystemComponent()->GetNumericAttribute(
				UPDHealthAttributeSet::GetHealthAttribute()), 100.0f - BaseDamage);
			Inventory->ServerAddItem(FPDItemInstance::MakeNew(TAG_DamageAmmo_Advanced, 12));
			TestTrue(TEXT("고급탄 재장전을 완료한다."), Rig.Magazine->TryStartReloadWithAmmo(TAG_DamageAmmo_Advanced));
			TestEqual(TEXT("장전 탄종의 배율이 2가 된다."), Rig.Magazine->GetLoadedAmmoDamageMultiplier(), 2.0f);
			Fire->ProcessShotBatch(Rig.MakeBatch(2, 1, Target));
			TestEqual(TEXT("고급탄은 무기별 기본 피해의 2배를 준다."), Target->GetPDAbilitySystemComponent()->GetNumericAttribute(
				UPDHealthAttributeSet::GetHealthAttribute()), 100.0f - BaseDamage * 3.0f);
			TestEqual(TEXT("교체 시 기존 기본탄 잔탄은 보존된다."), Inventory->CountByItemId(TAG_DamageAmmo_Basic), 11);
			TestEqual(TEXT("발당 탄약 한 발만 소비한다."), Rig.Magazine->GetCurrentMagazineAmmo(), 11);

			// 지연 피해는 준비 시의 탄종을 보존하고, 회복 수치는 탄약 배율로 늘리지 않는다.
			UPDApplyGameplayEffectFragment* Deferred = NewObject<UPDApplyGameplayEffectFragment>(Rig.Weapon);
			Deferred->EffectRecipe.EffectClass = UPDGE_Damage::StaticClass();
			FPDSetByCallerValueStruct& Damage = Deferred->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
			Damage.DataTag = TAG_PD_Data_Damage;
			Damage.Magnitude = BaseDamage;
			FPDActionExecutionContext Context;
			Context.SourceActor = Rig.Holder;
			Context.SourceAbilitySystem = Rig.Holder->GetPDAbilitySystemComponent();
			Context.DamageMultiplier = Rig.Magazine->GetLoadedAmmoDamageMultiplier();
			TestTrue(TEXT("고급탄 배율로 지연 피해를 준비한다."), Deferred->PrepareDeferredExecution(Context, Error));
			Context.DamageMultiplier = 1.0f;
			ATPSCharacterBase* DeferredTarget = PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, FVector(600, 0, 0));
			if (TestNotNull(TEXT("지연 피해 대상을 만든다."), DeferredTarget))
			{
				Context.TargetActor = DeferredTarget;
				Context.TargetAbilitySystem = DeferredTarget->GetPDAbilitySystemComponent();
				TestTrue(TEXT("준비된 지연 피해를 적용한다."), Deferred->Execute(Context));
				TestEqual(TEXT("나중에 배율이 달라져도 준비 시 피해를 유지한다."), Context.TargetAbilitySystem->GetNumericAttribute(
					UPDHealthAttributeSet::GetHealthAttribute()), 100.0f - BaseDamage * 2.0f);
				UPDApplyGameplayEffectFragment* Heal = NewObject<UPDApplyGameplayEffectFragment>(Rig.Weapon);
				Heal->EffectRecipe.EffectClass = UPDGE_Heal::StaticClass();
				FPDSetByCallerValueStruct& Healing = Heal->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
				Healing.DataTag = TAG_PD_Data_Heal;
				Healing.Magnitude = 10.0f;
				Context.DamageMultiplier = 2.0f;
				TestTrue(TEXT("회복 Effect를 준비한다."), Heal->PrepareDeferredExecution(Context, Error));
				TestTrue(TEXT("회복 Effect를 적용한다."), Heal->Execute(Context));
				TestEqual(TEXT("탄약 배율은 회복량에 적용되지 않는다."), Context.TargetAbilitySystem->GetNumericAttribute(
					UPDHealthAttributeSet::GetHealthAttribute()), 110.0f - BaseDamage * 2.0f);
			}
		}
		Rig.TearDown();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAmmoDamageProjectileTest,
	"PADO.Item.Weapon.AmmoDamage.LegacyAndProjectileSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAmmoDamageProjectileTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!Rig.SetUp([](UObject* Outer)
	{
		UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 12, EPDFireMode::SemiAutomatic, 0.2f);
		UPDApplyGameplayEffectFragment* Damage = NewObject<UPDApplyGameplayEffectFragment>(Weapon->UseAction);
		Damage->EffectRecipe.EffectClass = UPDGE_Damage::StaticClass();
		FPDSetByCallerValueStruct& Value = Damage->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
		Value.DataTag = TAG_PD_Data_Damage;
		Value.Magnitude = 20.0f;
		FPDActionHookStruct Hit;
		Hit.HookTag = TAG_PD_ActionHook_OnExecute;
		Hit.Fragments.Add(Damage);
		Weapon->UseAction->ActionHooks.Add(MoveTemp(Hit));
		return Weapon;
	}))
	{
		Rig.TearDown();
		return false;
	}
	ATPSCharacterBase* Target = PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, FVector(300, 0, 0));
	UPDGA_FireAction* Fire = Rig.FindFireAction();
	if (TestNotNull(TEXT("기존 사격 대상을 만든다."), Target) && TestNotNull(TEXT("기존 무기 Ability가 있다."), Fire))
	{
		TestEqual(TEXT("탄종 없는 기존 무기는 1배다."), Rig.Magazine->GetLoadedAmmoDamageMultiplier(), 1.0f);
		Fire->ProcessShotBatch(Rig.MakeBatch(1, 1, Target));
		TestEqual(TEXT("기존 무기의 기본 피해 20을 유지한다."), Target->GetPDAbilitySystemComponent()->GetNumericAttribute(
			UPDHealthAttributeSet::GetHealthAttribute()), 80.0f);
	}

	ATPSCharacterBase* ExplosionTarget = PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, FVector(1000, 0, 0));
	APDActionProjectile* Projectile = Rig.World->SpawnActor<APDActionProjectile>(FVector(1000, 0, 0), FRotator::ZeroRotator);
	if (TestNotNull(TEXT("투사체 피해 대상을 만든다."), ExplosionTarget) && TestNotNull(TEXT("투사체를 만든다."), Projectile))
	{
		UPDApplyGameplayEffectFragment* Damage = NewObject<UPDApplyGameplayEffectFragment>(Rig.Weapon);
		Damage->EffectRecipe.EffectClass = UPDGE_Damage::StaticClass();
		FPDSetByCallerValueStruct& Value = Damage->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
		Value.DataTag = TAG_PD_Data_Damage;
		Value.Magnitude = 20.0f;
		FPDProjectileLaunchConfigStruct Launch;
		Launch.ProjectileClass = APDActionProjectile::StaticClass();
		Launch.ProjectileMesh = NewObject<UStaticMesh>(Projectile);
		FPDProjectileExplosionConfigStruct Explosion;
		Explosion.ExplosionRadius = 50.0f;
		TestTrue(TEXT("발사 시 배율 2로 투사체 피해를 준비한다."), Projectile->InitializeProjectile(
			Launch, Explosion, { Damage }, {}, Rig.Holder->GetPDAbilitySystemComponent(), Rig.Weapon,
			Rig.Holder, Rig.Holder, FVector::ZeroVector, 2.0f));
		Value.Magnitude = 90.0f;
		// 폭발은 방어 무시다. 3단계 헬멧·조끼를 입어도 피해가 줄지 않는다.
		ExplosionTarget->GetPDAbilitySystemComponent()->SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), 3.0f);
		ExplosionTarget->GetPDAbilitySystemComponent()->SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 3.0f);
		TestTrue(TEXT("투사체를 폭발시킨다."), Projectile->Detonate());
		TestEqual(TEXT("원본 데이터가 바뀌어도 발사 시 피해 20×2를 방어 등급 없이 유지한다."), ExplosionTarget->GetPDAbilitySystemComponent()->GetNumericAttribute(
			UPDHealthAttributeSet::GetHealthAttribute()), 60.0f);
	}
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHeadshotConfigurationTest,
	"PADO.Item.Weapon.Headshot.ConfigurationAndHitRecord",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHeadshotConfigurationTest::RunTest(const FString& Parameters)
{
	UPDFireActionDefinition* Action = NewObject<UPDFireActionDefinition>();
	Action->ActionTargeting = NewObject<UPDSelfTargeting>(Action);
	FString Error;
	TestTrue(TEXT("기본 헤드샷 설정은 유효하다."), Action->Validate(Error));
	TestEqual(TEXT("기본 머리 피해는 2.5배다."), Action->GetHeadshotDamageMultiplier(), 2.5f);
	FHitResult Hit;
	Hit.BoneName = TEXT("head");
	const FPDFireShotHitStruct Record = FPDFireShotHitStruct::Make(nullptr, &Hit);
	const FHitResult Restored = Record.ToHitResult(FVector::ZeroVector, FVector(100, 0, 0));
	TestEqual(TEXT("발 기록 복원 뒤에도 명중 뼈를 보존한다."), Restored.BoneName, Hit.BoneName);

	// 머리 판정은 맞은 캐릭터의 골격 목록이 정한다. 플레이어·주민 기본값은 head다.
	const ATPSCharacterBase* Player = GetDefault<ATPSCharacterBase>();
	TestTrue(TEXT("플레이어의 head 뼈는 머리다."), APDCharacterBase::IsHeadHit(Player, Restored));
	for (FName Bone : TArray<FName>{ NAME_None, FName(TEXT("spine_03")), FName(TEXT("neck_01")), FName(TEXT("head_socket")) })
	{
		Hit.BoneName = Bone;
		TestFalse(TEXT("목·몸통·접두사가 비슷한 뼈·빈 이름은 머리가 아니다."), APDCharacterBase::IsHeadHit(Player, Hit));
	}
	Hit.BoneName = TEXT("head");
	TestFalse(TEXT("PADO 캐릭터가 아닌 대상에는 머리가 없다."), APDCharacterBase::IsHeadHit(nullptr, Hit));

	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	ATPSCharacterBase* Monster = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	if (TestNotNull(TEXT("다른 골격의 캐릭터를 만든다."), Monster))
	{
		FArrayProperty* Bones = FindFProperty<FArrayProperty>(APDCharacterBase::StaticClass(), TEXT("HeadHitBones"));
		*Bones->ContainerPtrToValuePtr<TArray<FName>>(Monster) = { FName(TEXT("head_x")), NAME_None };
		Hit.BoneName = TEXT("head_x");
		TestTrue(TEXT("다른 골격의 머리 뼈는 그 캐릭터의 목록으로 정한다."), APDCharacterBase::IsHeadHit(Monster, Hit));
		Hit.BoneName = TEXT("head");
		TestFalse(TEXT("목록에 없는 head는 그 골격에서 머리가 아니다."), APDCharacterBase::IsHeadHit(Monster, Hit));
		Hit.BoneName = NAME_None;
		TestFalse(TEXT("목록에 빈 이름이 있어도 뼈 없는 명중은 머리가 아니다."), APDCharacterBase::IsHeadHit(Monster, Hit));
		// 머리 판정이 없는 캐릭터는 BP에서 목록을 비우거나 None만 둔다. 둘 다 머리가 없다.
		Hit.BoneName = TEXT("head");
		*Bones->ContainerPtrToValuePtr<TArray<FName>>(Monster) = { NAME_None };
		TestFalse(TEXT("None만 있는 목록은 머리가 없다."), APDCharacterBase::IsHeadHit(Monster, Hit));
		Bones->ContainerPtrToValuePtr<TArray<FName>>(Monster)->Reset();
		TestFalse(TEXT("빈 목록은 머리가 없다."), APDCharacterBase::IsHeadHit(Monster, Hit));
	}
	PDTestWorldUtils::DestroyTestWorld(World);

	for (float Invalid : { 0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
	{
		Action->HeadshotDamageMultiplier = Invalid;
		TestFalse(TEXT("잘못된 배율은 데이터 검증에서 거부한다."), Action->Validate(Error));
		TestEqual(TEXT("잘못된 배율은 실행 중 1배로 쓴다."), Action->GetHeadshotDamageMultiplier(), 1.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHeadshotServerDamageTest,
	"PADO.Item.Weapon.Headshot.ServerDamage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDHeadshotServerDamageTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	// 실제 서버 사격 경로에서 두 명중 Hook과 두 종류의 ASC 소유 형태를 확인한다.
	for (FGameplayTag DamageHook : TArray<FGameplayTag>{ TAG_PD_ActionHook_OnExecute, TAG_PD_ActionHook_OnFirstHit })
	{
		for (bool bAITarget : { false, true })
		{
			FFireRig Rig;
			if (!TestTrue(TEXT("기본 피해 20인 무기를 준비한다."), Rig.SetUp([DamageHook](UObject* Outer)
			{
				UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 12, EPDFireMode::SemiAutomatic, 0.2f);
				// OnFirstHit 계약도 실제 총기처럼 명중 결과를 만드는 Targeting으로 검증한다.
				Weapon->UseAction->ActionTargeting = NewObject<UPDAimLineTraceTargeting>(Weapon->UseAction);
				UPDItemMagazineTrait* Magazine = const_cast<UPDItemMagazineTrait*>(Weapon->FindTrait<UPDItemMagazineTrait>());
				Magazine->Caliber = TAG_DamageAmmo_Caliber;
				Magazine->StartingAmmoItemId = TAG_DamageAmmo_Basic;
				UPDApplyGameplayEffectFragment* Damage = NewObject<UPDApplyGameplayEffectFragment>(Weapon->UseAction);
				Damage->EffectRecipe.EffectClass = UPDGE_Damage::StaticClass();
				FPDSetByCallerValueStruct& Value = Damage->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
				Value.DataTag = TAG_PD_Data_Damage;
				Value.Magnitude = 20.0f;
				FPDActionHookStruct HitHook;
				HitHook.HookTag = DamageHook;
				HitHook.Fragments.Add(Damage);
				Weapon->UseAction->ActionHooks.Add(MoveTemp(HitHook));
				return Weapon;
			})))
			{
				Rig.TearDown();
				continue;
			}

			auto MakeAmmo = [](FGameplayTag Id, float Multiplier)
			{
				UPDItemDefinition* Ammo = NewObject<UPDItemDefinition>();
				Ammo->ItemId = Id;
				Ammo->MaxStackSize = 60;
				Ammo->Weight = 0.01f;
				Ammo->Presentation.StaticMesh = NewObject<UStaticMesh>(Ammo);
				UPDItemAmmoTrait* Trait = NewObject<UPDItemAmmoTrait>(Ammo);
				Trait->Caliber = TAG_DamageAmmo_Caliber;
				Trait->DamageMultiplier = Multiplier;
				Ammo->Traits.Add(Trait);
				return Ammo;
			};
			UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
			FString Error;
			TestTrue(TEXT("기본탄과 고급탄을 등록한다."), Catalog->Initialize(
				{ const_cast<UPDItemDefinition*>(Rig.Weapon->GetItemDefinition()),
					MakeAmmo(TAG_DamageAmmo_Basic, 1.0f), MakeAmmo(TAG_DamageAmmo_Advanced, 2.0f) }, Error));
			UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Rig.Holder);
			UPDGA_FireAction* Fire = Rig.FindFireAction();
			if (!TestNotNull(TEXT("사수 인벤토리를 찾는다."), Inventory) || !TestNotNull(TEXT("서버 사격을 찾는다."), Fire))
			{
				Rig.TearDown();
				continue;
			}
			Inventory->SetCatalogOverride(Catalog);
			int32 TargetIndex = 0;
			auto MakeTarget = [&]() -> APDCharacterBase*
			{
				const FVector Location(300.0f + 150.0f * TargetIndex++, 0, 0);
				if (!bAITarget)
				{
					return PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, Location);
				}
				APDRangedEnemy* Enemy = Rig.World->SpawnActor<APDRangedEnemy>(Location, FRotator::ZeroRotator);
				if (Enemy)
				{
					Enemy->InitializeComponents();
					Enemy->InitializeAbilitySystem(Enemy->FindComponentByClass<UPDAbilitySystemComponent>(), Enemy);
				}
				return Enemy;
			};
			int32 ShotIndex = 1;
			auto FireAt = [&](FName Bone, float ExpectedHealth, bool bHasHitResult = true)
			{
				APDCharacterBase* Target = MakeTarget();
				if (TestNotNull(TEXT("플레이어나 주민 대상을 만든다."), Target) &&
					TestNotNull(TEXT("대상이 자기 ASC에 연결된다."), Target->GetPDAbilitySystemComponent()))
				{
					FPDFireShotBatchStruct Batch = Rig.MakeBatch(ShotIndex++, 1, Target);
					Batch.Shots[0].Traces[0].Hits[0].BoneName = Bone;
					Batch.Shots[0].Traces[0].Hits[0].bHasHitResult = bHasHitResult;
					Fire->ProcessShotBatch(Batch);
					TestEqual(TEXT("탄종·명중 부위·대상 유형에 맞는 피해를 적용한다."),
						Target->GetPDAbilitySystemComponent()->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), ExpectedHealth);
				}
			};
			FireAt(TEXT("head"), 50.0f);
			FireAt(TEXT("spine_03"), 80.0f);
			FireAt(NAME_None, 80.0f);
			FireAt(TEXT("head"), DamageHook == TAG_PD_ActionHook_OnExecute ? 80.0f : 100.0f, false);

			if (DamageHook == TAG_PD_ActionHook_OnExecute)
			{
				APDCharacterBase* HeadTarget = MakeTarget();
				APDCharacterBase* BodyTarget = MakeTarget();
				if (TestNotNull(TEXT("복수 명중의 머리 대상을 만든다."), HeadTarget) &&
					TestNotNull(TEXT("복수 명중의 몸통 대상을 만든다."), BodyTarget))
				{
					FPDFireShotBatchStruct Batch = Rig.MakeBatch(ShotIndex++, 1, HeadTarget);
					Batch.Shots[0].Traces[0].Hits[0].BoneName = TEXT("head");
					const FHitResult BodyHit(BodyTarget, nullptr, BodyTarget->GetActorLocation(), FVector::BackwardVector);
					Batch.Shots[0].Traces[0].Hits.Add(FPDFireShotHitStruct::Make(BodyTarget, &BodyHit));
					Fire->ProcessShotBatch(Batch);
					TestEqual(TEXT("복수 대상의 머리 피해는 50이다."), HeadTarget->GetPDAbilitySystemComponent()->GetNumericAttribute(
						UPDHealthAttributeSet::GetHealthAttribute()), 50.0f);
					TestEqual(TEXT("앞 대상의 헤드샷 배율이 다음 몸통 대상에 누적되지 않는다."), BodyTarget->GetPDAbilitySystemComponent()->GetNumericAttribute(
						UPDHealthAttributeSet::GetHealthAttribute()), 80.0f);
				}
			}
			Inventory->ServerAddItem(FPDItemInstance::MakeNew(TAG_DamageAmmo_Advanced, 12));
			TestTrue(TEXT("고급탄으로 실제 재장전한다."), Rig.Magazine->TryStartReloadWithAmmo(TAG_DamageAmmo_Advanced));
			FireAt(TEXT("head"), 0.0f);
			FireAt(TEXT("spine_03"), 60.0f);
			Rig.TearDown();
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDImpactCueSelectionTest,
	"PADO.Item.Weapon.FireAction.ImpactCueSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDImpactCueSelectionTest::RunTest(const FString& Parameters)
{
	const FGameplayTag DefaultCue =
		FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.Weapon.Impact.Default"), false);
	const FGameplayTag BlockedCue =
		FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.Weapon.Impact.Blocked"), false);
	UPDExecuteGameplayCueFragment* Cue = NewObject<UPDExecuteGameplayCueFragment>(GetTransientPackage());
	Cue->CueTag = DefaultCue;

	FPDActionExecutionContext Context;
	TestTrue(TEXT("막히지 않은 명중은 기본 Cue다."), Cue->ResolveCueTag(Context) == DefaultCue);
	Context.bArmorBlocked = true;
	TestTrue(TEXT("막힘 Cue가 없으면 막혀도 기본 Cue다."), Cue->ResolveCueTag(Context) == DefaultCue);
	Cue->BlockedCueTag = BlockedCue;
	TestTrue(TEXT("막힌 명중은 막힘 Cue다."), Cue->ResolveCueTag(Context) == BlockedCue);
	Context.bArmorBlocked = false;
	TestTrue(TEXT("막힘 Cue가 있어도 막히지 않으면 기본 Cue다."), Cue->ResolveCueTag(Context) == DefaultCue);

	FString Error;
	TestTrue(TEXT("막힘 Cue 설정은 유효하다."), Cue->Validate(Error));
	Cue->BlockedCueTag = TAG_PD_Damage_Part_Head;
	TestFalse(TEXT("GameplayCue가 아닌 막힘 태그는 거부한다."), Cue->Validate(Error));

	Cue->BlockedCueTag = BlockedCue;
	Cue->bAttachToSourceItem = true;
	TestTrue(TEXT("아이템에 붙이는 Cue 설정은 유효하다."), Cue->Validate(Error));
	Cue->ItemSocketName = TEXT("Muzzle");
	TestFalse(TEXT("소켓은 Cue Notify가 정하므로 ItemSocketName과 함께 쓰지 못한다."), Cue->Validate(Error));
	Cue->ItemSocketName = NAME_None;
	Cue->bPlayAtShotEnd = true;
	TestFalse(TEXT("이번 발이 멈춘 곳에서 재생하는 Cue는 아이템에 붙이지 못한다."), Cue->Validate(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDImpactArmorOutcomeTest,
	"PADO.Item.Weapon.FireAction.ImpactArmorOutcome",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDImpactArmorOutcomeTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	UPDImpactRecordTestFragment* Record = nullptr;
	FFireRig Rig;
	if (!TestTrue(TEXT("연출 문맥을 기록하는 무기를 준비한다."), Rig.SetUp([&Record](UObject* Outer)
	{
		UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 12, EPDFireMode::SemiAutomatic, 0.2f);
		Record = NewObject<UPDImpactRecordTestFragment>(Weapon->UseAction);
		FPDActionHookStruct Hook;
		Hook.HookTag = TAG_PD_ActionHook_OnExecute;
		Hook.Fragments.Add(Record);
		Weapon->UseAction->ActionHooks.Add(MoveTemp(Hook));
		return Weapon;
	})))
	{
		Rig.TearDown();
		return false;
	}

	ATPSCharacterBase* Target = PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, FVector(300.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("대상을 만든다."), Target))
	{
		Rig.TearDown();
		return false;
	}
	UAbilitySystemComponent& TargetSystem = *Target->GetAbilitySystemComponent();

	// 관찰자처럼 발 묶음만으로 연출한다. 관통력은 발에 실린 값이다.
	auto PresentIsBlocked = [&](FName Bone, int32 Penetration)
	{
		FPDFireShotBatchStruct Batch = Rig.MakeBatch(1, 1, Target);
		Batch.Shots[0].ArmorPenetration = Penetration;
		Batch.Shots[0].Traces[0].Hits[0].BoneName = Bone;
		Record->BlockedResults.Reset();
		UPDGA_FireAction::PresentShotBatch(Rig.Holder->GetPDAbilitySystemComponent(), Batch);
		TestEqual(TEXT("명중마다 대상 연출이 한 번 돈다."), Record->BlockedResults.Num(), 1);
		return Record->BlockedResults.Num() == 1 && Record->BlockedResults[0];
	};

	const FName Head(TEXT("head"));
	const FName Spine(TEXT("spine_03"));
	TestFalse(TEXT("방어구가 없으면 막히지 않는다."), PresentIsBlocked(Spine, 0));

	// 헬멧 1단계, 조끼 2단계다.
	TargetSystem.SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), 1.0f);
	TargetSystem.SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 2.0f);
	TestTrue(TEXT("몸통은 조끼 등급에 막힌다."), PresentIsBlocked(Spine, 0));
	TestTrue(TEXT("관통력이 조끼 등급보다 낮으면 막힌다."), PresentIsBlocked(Spine, 1));
	TestFalse(TEXT("관통력이 조끼 등급과 같으면 관통이다."), PresentIsBlocked(Spine, 2));
	TestTrue(TEXT("머리는 헬멧 등급에 막힌다."), PresentIsBlocked(Head, 0));
	TestFalse(TEXT("관통력이 헬멧 등급과 같으면 머리는 관통이다."), PresentIsBlocked(Head, 1));

	// 끝점의 대상 유무가 트레이서 탄착을 가른다.
	FHitResult TargetStop(Target, nullptr, FVector(300.0f, 0.0f, 100.0f), FVector::BackwardVector);
	TargetStop.bBlockingHit = true;
	FPDFireShotTraceStruct StoppedOnTarget;
	StoppedOnTarget.SetShotResult(TargetStop);
	StoppedOnTarget.Hits.Add(FPDFireShotHitStruct::Make(Target, &TargetStop));
	TestTrue(TEXT("대상에 맞아 멈춘 탄은 그 대상을 싣는다."), StoppedOnTarget.MakeShotResult().GetActor() == Target);
	FPDFireShotTraceStruct PassedToWall = StoppedOnTarget;
	PassedToWall.ShotEnd = FVector(900.0f, 0.0f, 100.0f);
	TestNull(TEXT("대상을 지나 벽에 멈춘 탄은 대상을 싣지 않는다."), PassedToWall.MakeShotResult().GetActor());
	FPDFireShotTraceStruct WallOnly = PassedToWall;
	WallOnly.Hits.Reset();
	TestNull(TEXT("벽에 멈춘 탄은 대상이 없다."), WallOnly.MakeShotResult().GetActor());

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDArmorServerDamageTest,
	"PADO.Item.Weapon.Armor.ServerDamage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDArmorServerDamageTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	UPDItemDefinition* Basic = LoadObject<UPDItemDefinition>(nullptr,
		TEXT("/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_Rifle_Basic.DA_Item_Ammo_Rifle_Basic"));
	UPDItemDefinition* Advanced = LoadObject<UPDItemDefinition>(nullptr,
		TEXT("/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_Rifle_Advanced.DA_Item_Ammo_Rifle_Advanced"));
	UPDItemDefinition* ArmorPiercing = LoadObject<UPDItemDefinition>(nullptr,
		TEXT("/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_Rifle_ArmorPiercing.DA_Item_Ammo_Rifle_ArmorPiercing"));
	UPDItemDefinition* EliteVest = LoadObject<UPDItemDefinition>(nullptr,
		TEXT("/Game/PADO/Item/Definition/Equipment/DA_Item_Vest_Elite.DA_Item_Vest_Elite"));
	if (!TestNotNull(TEXT("소총 일반탄"), Basic) || !TestNotNull(TEXT("소총 고급탄"), Advanced) ||
		!TestNotNull(TEXT("소총 철갑탄"), ArmorPiercing) || !TestNotNull(TEXT("중장갑 조끼"), EliteVest))
	{
		return false;
	}
	// 실제 서버 사격 경로에서 부위별 방어 등급·탄종 관통력·연구 배율·보스 예외를 확인한다.
	FFireRig Rig;
	if (!TestTrue(TEXT("기본 피해 20인 무기를 준비한다."), Rig.SetUp([Basic](UObject* Outer)
	{
		UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 12, EPDFireMode::SemiAutomatic, 0.2f);
		Weapon->ItemTags.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Gun")));
		UPDItemMagazineTrait* Magazine = const_cast<UPDItemMagazineTrait*>(Weapon->FindTrait<UPDItemMagazineTrait>());
		Magazine->Caliber = FGameplayTag::RequestGameplayTag(TEXT("Item.Caliber.Rifle"));
		Magazine->StartingAmmoItemId = Basic->ItemId;
		UPDApplyGameplayEffectFragment* Damage = NewObject<UPDApplyGameplayEffectFragment>(Weapon->UseAction);
		Damage->EffectRecipe.EffectClass = UPDGE_Damage::StaticClass();
		FPDSetByCallerValueStruct& Value = Damage->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
		Value.DataTag = TAG_PD_Data_Damage;
		Value.Magnitude = 20.0f;
		FPDActionHookStruct HitHook;
		HitHook.HookTag = TAG_PD_ActionHook_OnExecute;
		HitHook.Fragments.Add(Damage);
		Weapon->UseAction->ActionHooks.Add(MoveTemp(HitHook));
		return Weapon;
	})))
	{
		Rig.TearDown();
		return false;
	}

	UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
	FString Error;
	if (!Catalog->Initialize({ const_cast<UPDItemDefinition*>(Rig.Weapon->GetItemDefinition()), Basic, Advanced, ArmorPiercing, EliteVest }, Error))
	{
		AddError(Error);
		Rig.TearDown();
		return false;
	}
	UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Rig.Holder);
	UPDGA_FireAction* Fire = Rig.FindFireAction();
	if (!TestNotNull(TEXT("사수 인벤토리를 찾는다."), Inventory) || !TestNotNull(TEXT("서버 사격을 찾는다."), Fire))
	{
		Rig.TearDown();
		return false;
	}
	Inventory->SetCatalogOverride(Catalog);

	int32 TargetIndex = 0;
	int32 ShotIndex = 1;
	// 헬멧 1단계·조끼 2단계를 입은 새 플레이어에게 한 발을 맞히고 줄어든 체력을 돌려준다.
	auto FireAtArmored = [&](FName Bone) -> float
	{
		ATPSCharacterBase* Target = PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, FVector(300.0f + 150.0f * TargetIndex++, 0, 0));
		if (!TestNotNull(TEXT("방어구를 입은 대상을 만든다."), Target))
		{
			return -1.0f;
		}
		UAbilitySystemComponent* TargetASC = Target->GetAbilitySystemComponent();
		TargetASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetHeadArmorGradeAttribute(), 1.0f);
		TargetASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), 2.0f);
		FPDFireShotBatchStruct Batch = Rig.MakeBatch(ShotIndex++, 1, Target);
		Batch.Shots[0].Traces[0].Hits[0].BoneName = Bone;
		Fire->ProcessShotBatch(Batch);
		return 100.0f - TargetASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute());
	};

	TestEqual(TEXT("기본탄 관통력은 0이다."), Rig.Magazine->GetLoadedAmmoPenetration(), 0);
	TestEqual(TEXT("머리는 2.5배 뒤 헬멧 1단계로 절반이다(50/2)."), FireAtArmored(TEXT("head")), 25.0f);
	TestEqual(TEXT("몸통은 조끼 2단계로 4분의 1이다(20/4)."), FireAtArmored(TEXT("spine_03")), 5.0f);
	TestEqual(TEXT("팔·다리처럼 머리 목록에 없는 뼈도 조끼 등급이다."), FireAtArmored(TEXT("upperarm_l")), 5.0f);

	Inventory->ServerCreateItem(Advanced->ItemId, 12);
	TestTrue(TEXT("고급탄으로 재장전한다."), Rig.Magazine->TryStartReloadWithAmmo(Advanced->ItemId));
	TestEqual(TEXT("고급탄 관통력은 1이다."), Rig.Magazine->GetLoadedAmmoPenetration(), 1);
	TestEqual(TEXT("고급탄은 1단계 헬멧을 통과한다."), FireAtArmored(TEXT("head")), 60.0f);
	TestEqual(TEXT("고급탄은 2단계 조끼에 절반의 피해를 준다."), FireAtArmored(TEXT("spine_03")), 12.0f);

	UAbilitySystemComponent* ShooterASC = Rig.Holder->GetAbilitySystemComponent();
	ShooterASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetGunDamageBonusAttribute(), 0.5f);
	TestEqual(TEXT("연구 총기 피해는 방어 계산 전 원피해에 곱한다."), FireAtArmored(TEXT("spine_03")), 18.0f);
	UPDItemDefinition* WeaponDefinition = const_cast<UPDItemDefinition*>(Rig.Weapon->GetItemDefinition());
	const FGameplayTag GunCategory = FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Gun"));
	WeaponDefinition->ItemTags.RemoveTag(GunCategory);
	TestEqual(TEXT("총 분류가 없는 무기는 총기 피해 연구를 받지 않는다."), FireAtArmored(TEXT("spine_03")), 12.0f);
	WeaponDefinition->ItemTags.AddTag(GunCategory);
	ATPSCharacterBase* Bystander = PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, FVector(-500, 0, 0));
	if (TestNotNull(TEXT("사격이 아닌 피해 대상을 만든다."), Bystander))
	{
		UPDGE_Damage::ApplyDamage(*ShooterASC, *Bystander->GetAbilitySystemComponent(), 20.0f, Rig.Holder);
		TestEqual(TEXT("연구 총기 피해는 사격이 아닌 피해에 적용되지 않는다."), Bystander->GetAbilitySystemComponent()->GetNumericAttribute(
			UPDHealthAttributeSet::GetHealthAttribute()), 80.0f);
	}

	APDBigOne* Boss = Rig.World->SpawnActor<APDBigOne>(FVector(0, 800, 0), FRotator::ZeroRotator);
	UPDAbilitySystemComponent* BossASC = Boss ? Boss->FindComponentByClass<UPDAbilitySystemComponent>() : nullptr;
	if (TestNotNull(TEXT("보스를 만든다."), Boss) && TestNotNull(TEXT("보스 ASC가 있다."), BossASC))
	{
		Boss->InitializeComponents();
		Boss->InitializeAbilitySystem(BossASC, Boss);
		BossASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), 1000.0f);
		BossASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 1000.0f);
		// BP_PDBigOne처럼 머리 바디 이름(head_x)이 목록(기본 head)에 없으면 머리 배율이 붙지 않는다.
		FPDFireShotBatchStruct Batch = Rig.MakeBatch(ShotIndex++, 1, Boss);
		Batch.Shots[0].Traces[0].Hits[0].BoneName = TEXT("head_x");
		Fire->ProcessShotBatch(Batch);
		TestEqual(TEXT("목록에 없는 머리 바디는 머리 배율이 없다."),
			BossASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 964.0f);
		// 보스도 목록을 채우면 머리 판정을 쓸 수 있다.
		FArrayProperty* Bones = FindFProperty<FArrayProperty>(APDCharacterBase::StaticClass(), TEXT("HeadHitBones"));
		*Bones->ContainerPtrToValuePtr<TArray<FName>>(Boss) = { FName(TEXT("head_x")) };
		Batch = Rig.MakeBatch(ShotIndex++, 1, Boss);
		Batch.Shots[0].Traces[0].Hits[0].BoneName = TEXT("head_x");
		Fire->ProcessShotBatch(Batch);
		TestEqual(TEXT("목록에 넣은 보스의 머리는 머리 배율을 받는다."),
			BossASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute()), 874.0f);
	}

	ShooterASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetGunDamageBonusAttribute(), 0.0f);
	APDRangedEnemy* Enemy = Rig.World->SpawnActor<APDRangedEnemy>(FVector(0, 1200, 0), FRotator::ZeroRotator);
	if (TestNotNull(TEXT("방어구를 교체할 적을 생성한다."), Enemy))
	{
		Enemy->InitializeComponents();
		UPDAbilitySystemComponent* EnemyASC = Enemy->FindComponentByClass<UPDAbilitySystemComponent>();
		Enemy->InitializeAbilitySystem(EnemyASC, Enemy);
		UPDInventoryComponent* EnemyInventory = Enemy->GetInventoryComponent();
		EnemyInventory->SetCatalogOverride(Catalog);
		auto ShootEnemy = [&](FName Bone)
		{
			const FGameplayAttribute Health = UPDHealthAttributeSet::GetHealthAttribute();
			EnemyASC->SetNumericAttributeBase(Health, 100.0f);
			FPDFireShotBatchStruct Batch = Rig.MakeBatch(ShotIndex++, 1, Enemy);
			Batch.Shots[0].Traces[0].Hits[0].BoneName = Bone;
			Fire->ProcessShotBatch(Batch);
			return 100.0f - EnemyASC->GetNumericAttribute(Health);
		};
		TestEqual(TEXT("맨몸인 적에게 고급탄은 24 피해를 준다."), ShootEnemy(TEXT("spine_03")), 24.0f);
		TestEqual(TEXT("적에게 중장갑 조끼를 지급한다."), EnemyInventory->ServerCreateItem(EliteVest->ItemId, 1), EPDItemContainerResult::Success);
		TestEqual(TEXT("적이 조끼를 착용한다."), EnemyInventory->ServerRequestItemAction(
			EPDInventoryCommandType::Equip, 0, UPDInventoryComponent::BodyArmorSlot).Status, EPDInventoryCommandStatus::Applied);
		TestEqual(TEXT("3단계 조끼를 입은 적에게 고급탄은 6 피해를 준다."), ShootEnemy(TEXT("spine_03")), 6.0f);
		TestEqual(TEXT("고급탄이 방어구 없는 머리에 적중한다."), ShootEnemy(TEXT("head")), 60.0f);

		Inventory->ServerCreateItem(ArmorPiercing->ItemId, 12);
		TestTrue(TEXT("철갑탄으로 재장전한다."), Rig.Magazine->TryStartReloadWithAmmo(ArmorPiercing->ItemId));
		TestEqual(TEXT("철갑탄 관통력은 3이다."), Rig.Magazine->GetLoadedAmmoPenetration(), 3);
		TestEqual(TEXT("철갑탄은 적의 3단계 조끼에 기본 피해를 준다."), ShootEnemy(TEXT("spine_03")), 20.0f);
		TestEqual(TEXT("철갑탄은 노출된 머리에 무기의 머리 배율을 적용한다."), ShootEnemy(TEXT("head")), 50.0f);
		TestEqual(TEXT("철갑탄은 플레이어의 2단계 조끼에도 같은 몸통 피해를 준다."), FireAtArmored(TEXT("spine_03")), 20.0f);
	}
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDArmorPiercingCalibersTest,
	"PADO.Item.Weapon.AmmoDamage.ArmorPiercingCalibers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDArmorPiercingCalibersTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	struct FCaliberCase
	{
		const TCHAR* WeaponAsset;
		const TCHAR* AmmoCaliber;
		int32 Pellets;
		float BodyDamagePerShot;
	};
	const FCaliberCase Cases[] = {
		{TEXT("Pistol"), TEXT("Pistol"), 1, 20.f},
		{TEXT("Shotgun"), TEXT("Shotgun"), 8, 96.f},
		{TEXT("AssaultRifle"), TEXT("Rifle"), 1, 22.f},
		{TEXT("SniperRifle"), TEXT("Sniper"), 1, 100.f}
	};
	auto LoadItem = [](const FString& AssetName, const TCHAR* Subfolder = TEXT(""))
	{
		const FString Path = FString::Printf(TEXT("/Game/PADO/Item/Definition/%s%s.%s"), Subfolder, *AssetName, *AssetName);
		return LoadObject<UPDItemDefinition>(nullptr, *Path);
	};
	for (const FCaliberCase& Entry : Cases)
	{
		const FString WeaponName(Entry.WeaponAsset);
		const FString AmmoPrefix = FString::Printf(TEXT("DA_Item_Ammo_%s_"), Entry.AmmoCaliber);
		UPDItemDefinition* Weapon = LoadItem(TEXT("DA_Item_") + WeaponName);
		UPDItemDefinition* Basic = LoadItem(AmmoPrefix + TEXT("Basic"), TEXT("Ammo/"));
		UPDItemDefinition* AP = LoadItem(AmmoPrefix + TEXT("ArmorPiercing"), TEXT("Ammo/"));
		if (!TestNotNull(WeaponName, Weapon) || !TestNotNull(AmmoPrefix + TEXT("Basic"), Basic)
			|| !TestNotNull(AmmoPrefix + TEXT("ArmorPiercing"), AP)) continue;

		UPDItemCatalog* Catalog = NewObject<UPDItemCatalog>();
		FString Error;
		if (!Catalog->Initialize({Weapon, Basic, AP}, Error))
		{
			AddError(Error);
			continue;
		}
		const UPDItemMagazineTrait* Magazine = Weapon->FindTrait<UPDItemMagazineTrait>();
		if (!TestNotNull(WeaponName + TEXT(" magazine"), Magazine)) continue;
		if (!TestTrue(WeaponName + TEXT(" accepts its AP round"), Catalog->IsAmmoFor(AP->ItemId, *Magazine))) continue;

		FFireRig Rig;
		ON_SCOPE_EXIT { Rig.TearDown(); };
		const bool bEquipped = Rig.SetUp([Weapon](UObject* Outer)
		{
			// 시험용 손 메시에는 꺼내기·재장전 애니메이션이 없다. 사격, 탄창 및 탄약은 실제 무기 설정을 쓴다.
			UPDItemDefinition* Copy = DuplicateObject<UPDItemDefinition>(Weapon, Outer);
			Copy->Presentation.HolderSocketNameOverride = NAME_None;
			const_cast<UPDItemMagazineTrait*>(Copy->FindTrait<UPDItemMagazineTrait>())->ReloadMontage = nullptr;
			if (auto* Draw = const_cast<UPDItemDrawTrait*>(Copy->FindTrait<UPDItemDrawTrait>())) Draw->DrawMontage = nullptr;
			return Copy;
		});
		if (!TestTrue(WeaponName + TEXT(" equips"), bEquipped)) continue;
		UPDInventoryComponent* Inventory = UPDInventoryComponent::FindForPawn(Rig.Holder);
		UPDGA_FireAction* Fire = Rig.FindFireAction();
		if (!TestNotNull(WeaponName + TEXT(" inventory"), Inventory) || !TestNotNull(WeaponName + TEXT(" fire action"), Fire)) continue;
		Inventory->SetCatalogOverride(Catalog);
		TestEqual(WeaponName + TEXT(" supplies AP rounds"), Inventory->ServerCreateItem(AP->ItemId, 2), EPDItemContainerResult::Success);
		if (!TestTrue(WeaponName + TEXT(" reloads AP from inventory"), Rig.Magazine->TryStartReloadWithAmmo(AP->ItemId))) continue;
		const FPDItemInstance Saved = Rig.Weapon->GetItemInstance();
		TestEqual(WeaponName + TEXT(" records the selected ammo kind"), Saved.LoadedAmmoItemId, AP->ItemId);
		TestEqual(WeaponName + TEXT(" records both rounds"), Saved.LoadedAmmo, 2);
		TestTrue(WeaponName + TEXT(" restores persisted magazine"), Rig.Magazine->InitializeMagazineWithAmmo(Saved.LoadedAmmo, Saved.LoadedAmmoItemId));
		TestEqual(WeaponName + TEXT(" restored AP damage multiplier"), Rig.Magazine->GetLoadedAmmoDamageMultiplier(), 1.f);
		TestEqual(WeaponName + TEXT(" restored AP penetration"), Rig.Magazine->GetLoadedAmmoPenetration(), 3);

		ATPSCharacterBase* Target = PDCharacterTestUtils::SpawnPlayerCharacter(Rig.World, FVector(300, 0, 0));
		if (!TestNotNull(WeaponName + TEXT(" target"), Target)) continue;
		UAbilitySystemComponent* ASC = Target->GetAbilitySystemComponent();
		ASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), 300.f);
		const FGameplayAttribute Health = UPDHealthAttributeSet::GetHealthAttribute();
		for (const int32 Armor : {0, 3})
		{
			ASC->SetNumericAttributeBase(Health, 300.f);
			ASC->SetNumericAttributeBase(UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), Armor);
			FPDFireShotBatchStruct Batch = Rig.MakeBatch(Armor == 0 ? 1 : 2, 1, Target);
			const FPDFireShotTraceStruct BodyHit = Batch.Shots[0].Traces[0];
			Batch.Shots[0].Traces.Init(BodyHit, Entry.Pellets);
			Fire->ProcessShotBatch(Batch);
			TestEqual(FString::Printf(TEXT("%s AP body damage against grade %d"), *WeaponName, Armor),
				300.f - ASC->GetNumericAttribute(Health), Entry.BodyDamagePerShot);
		}
		TestEqual(WeaponName + TEXT(" spends one round per trigger pull"), Rig.Magazine->GetCurrentMagazineAmmo(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSpreadStateAndTraceTest,
	"PADO.Item.Weapon.Spread.StateAndTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDSpreadStateAndTraceTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("퍼짐을 쓰는 총기와 사수를 준비한다."), Rig.SetUp([](UObject* Outer)
	{
		UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 5, EPDFireMode::SemiAutomatic, 0.2f);
		Weapon->UseAction->ActionTargeting = NewObject<UPDAimLineTraceTargeting>(Weapon->UseAction);
		return Weapon;
	})))
	{
		Rig.TearDown();
		return false;
	}
	UPDAimLineTraceTargeting* Targeting = Cast<UPDAimLineTraceTargeting>(
		Rig.Weapon->GetItemDefinition()->UseAction->ActionTargeting);
	Targeting->TraceDistance = 1000.0f;
	FString Error;
	TestTrue(TEXT("기본 퍼짐 설정이 유효하다."), Targeting->Validate(Error));
	TestEqual(TEXT("견착 시험 반각은 1.5도다."), Targeting->GetSpreadHalfAngleDegrees(Rig.Holder), 1.5f);
	TestEqual(TEXT("조준 단계가 없는 사수는 견착 퍼짐을 쓴다."), Targeting->GetSpreadHalfAngleDegrees(nullptr), 1.5f);
	TestNotNull(TEXT("이동 컴포넌트가 있다."), Rig.Holder->GetCharacterMovement());
	FPDActionTargetingContext Context;
	Context.SourceActor = Rig.Holder;
	Context.SourceObject = Rig.Weapon->GetAbilitySourceComponent();
	FVector EyeLocation;
	FRotator EyeRotation;
	Rig.Holder->GetActorEyesViewPoint(EyeLocation, EyeRotation);
	const FVector Forward = EyeRotation.Vector();

	// 실제 판정 방향을 모아서 원뿔 경계와 상태별 정확도 차이를 확인한다.
	auto Sample = [&](EPDAimState AimState, FVector Velocity, float ExpectedHalfAngle)
	{
		Rig.Holder->SetAimState(AimState);
		Rig.Holder->GetCharacterMovement()->Velocity = Velocity;
		TestEqual(TEXT("조준과 실제 수평 속도에 맞는 반각을 쓴다."),
			Targeting->GetSpreadHalfAngleDegrees(Rig.Holder), ExpectedHalfAngle);
		double SumAngle = 0.0;
		for (int32 Index = 0; Index < 64; ++Index)
		{
			FPDActionTargetingResult Result;
			Targeting->GatherTargets(Context, Result);
			TestTrue(TEXT("빗나간 발도 궤적 결과를 만든다."), Result.bHasShotResult);
			const FVector Direction = (Result.ShotResult.TraceEnd - Result.ShotResult.TraceStart).GetSafeNormal();
			const double Angle = FMath::RadiansToDegrees(FMath::Acos(
				FMath::Clamp(FVector::DotProduct(Forward, Direction), -1.0, 1.0)));
			TestTrue(TEXT("각 발은 설정한 퍼짐 원뿔 안에 있다."), Angle <= ExpectedHalfAngle + 0.01);
			TestEqual(TEXT("퍼짐에도 사거리를 유지한다."),
				FVector::Dist(Result.ShotResult.TraceStart, Result.ShotResult.TraceEnd), 1000.0, 0.01);
			SumAngle += Angle;
		}
		return SumAngle / 64.0;
	};
	const double Shouldered = Sample(EPDAimState::Shouldered, FVector::ZeroVector, 1.5f);
	const double Aiming = Sample(EPDAimState::Aiming, FVector::ZeroVector, 0.35f);
	const double MovingShouldered = Sample(EPDAimState::Shouldered, FVector(200, 0, 0), 3.0f);
	const double MovingAiming = Sample(EPDAimState::Aiming, FVector(0, 200, 0), 0.7f);
	TestTrue(TEXT("견착 사격은 실제로 중심에서 퍼진다."), Shouldered > 0.1);
	TestTrue(TEXT("조준 사격이 견착보다 좁게 퍼진다."), Aiming < Shouldered * 0.5);
	TestTrue(TEXT("견착 이동 사격이 정지보다 넓게 퍼진다."), MovingShouldered > Shouldered * 1.3);
	TestTrue(TEXT("조준 이동 사격도 정지보다 넓게 퍼진다."), MovingAiming > Aiming * 1.3);

	Rig.Holder->SetAimState(EPDAimState::Shouldered);
	Rig.Holder->GetCharacterMovement()->Velocity = FVector(0, 0, -500);
	TestEqual(TEXT("수직 낙하만으로 이동 배율을 적용하지 않는다."), Targeting->GetSpreadHalfAngleDegrees(Rig.Holder), 1.5f);
	Rig.Holder->GetCharacterMovement()->Velocity = FVector(10, 0, 0);
	TestEqual(TEXT("속도 기준 이하에서는 이동 배율을 적용하지 않는다."), Targeting->GetSpreadHalfAngleDegrees(Rig.Holder), 1.5f);
	Targeting->ShoulderedSpreadHalfAngle = 0.0f;
	Targeting->AimingSpreadHalfAngle = 0.0f;
	TestTrue(TEXT("0도는 유효한 퍼짐 끄기 설정이다."), Targeting->Validate(Error));
	TestEqual(TEXT("견착 퍼짐을 끄면 이동 중에도 직선이다."), Sample(EPDAimState::Shouldered, FVector(200, 0, 0), 0.0f), 0.0, 0.0001);
	TestEqual(TEXT("조준 퍼짐을 끄면 이동 중에도 직선이다."), Sample(EPDAimState::Aiming, FVector(200, 0, 0), 0.0f), 0.0, 0.0001);

	for (float Invalid : { -1.0f, 90.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
	{
		Targeting->ShoulderedSpreadHalfAngle = Invalid;
		TestFalse(TEXT("잘못된 견착 퍼짐을 거절한다."), Targeting->Validate(Error));
		Targeting->ShoulderedSpreadHalfAngle = 1.5f;
		Targeting->AimingSpreadHalfAngle = Invalid;
		TestFalse(TEXT("잘못된 조준 퍼짐을 거절한다."), Targeting->Validate(Error));
		Targeting->AimingSpreadHalfAngle = 0.35f;
	}
	for (float Invalid : { 0.5f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
	{
		Targeting->MovingSpreadMultiplier = Invalid;
		TestFalse(TEXT("잘못된 이동 배율을 거절한다."), Targeting->Validate(Error));
	}
	Targeting->MovingSpreadMultiplier = 2.0f;
	for (float Invalid : { -1.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
	{
		Targeting->MovementSpeedThreshold = Invalid;
		TestFalse(TEXT("잘못된 속도 기준을 거절한다."), Targeting->Validate(Error));
	}
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFirstShotAccuracyTest,
	"PADO.Item.Weapon.Spread.FirstShotAccuracy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFirstShotAccuracyTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	const FGameplayTag Weapons[] = {
		TAG_PD_Item_Id_Weapon_AssaultRifle,
		FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Weapon.Pistol"))
	};
	for (const FGameplayTag WeaponId : Weapons)
	{
		AddInfo(FString::Printf(TEXT("Testing %s"), *WeaponId.ToString()));
		FFireRig Rig;
		if (!TestTrue(TEXT("Prepare a weapon and shooter"), Rig.SetUp([WeaponId](UObject* Outer)
		{
			UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 5, EPDFireMode::SemiAutomatic, .1f);
			Weapon->ItemId = WeaponId;
			Weapon->UseAction->ActionTargeting = NewObject<UPDAimLineTraceTargeting>(Weapon->UseAction);
			return Weapon;
		})))
		{
			Rig.TearDown();
			return false;
		}

		APlayerController* Controller = Rig.World->SpawnActor<APlayerController>();
		if (!TestNotNull(TEXT("Prepare a player controller"), Controller))
		{
			Rig.TearDown();
			return false;
		}
		Controller->PlayerState = Rig.Holder->GetPlayerState();
		Controller->Possess(Rig.Holder);
		Rig.Holder->SetAimState(EPDAimState::Shouldered);
		TestNotNull(TEXT("The equipped weapon uses first-shot accuracy"), Rig.HeldItems->GetFirstShotAccuracyAction(Rig.Weapon));
		const auto* Targeting = CastChecked<UPDAimLineTraceTargeting>(Rig.Weapon->GetItemDefinition()->UseAction->ActionTargeting);
		const auto CurrentSpread = [&] { return Targeting->GetSpreadHalfAngleDegrees(Rig.Holder); };
		TestEqual(TEXT("A settled stationary first shot has no spread"), CurrentSpread(), 0.f);

		FPDActionTargetingContext Context;
		Context.SourceActor = Rig.Holder;
		Context.SourceObject = Rig.Weapon->GetAbilitySourceComponent();
		FPDActionTargetingResult Result;
		Targeting->GatherTargets(Context, Result);
		FVector ViewLocation;
		FRotator ViewRotation;
		PDViewPoint::GetActorViewPoint(*Rig.Holder, ViewLocation, ViewRotation);
		TestTrue(TEXT("The first shot travels along the view direction"), Result.bHasShotResult &&
			(Result.ShotResult.TraceEnd - Result.ShotResult.TraceStart).GetSafeNormal().Equals(ViewRotation.Vector(), .0001));

		Rig.Holder->GetCharacterMovement()->Velocity = FVector(200., 0., 0.);
		TestEqual(TEXT("Movement still introduces spread before firing"), CurrentSpread(), 1.5f);
		Rig.Holder->GetCharacterMovement()->Velocity = FVector::ZeroVector;
		Rig.HeldItems->PressHeldItemUse();
		Rig.HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("A real shot adds spread for the following shot"), Rig.ShotCount, 1);
		const float SpreadAfterFirst = CurrentSpread();
		TestTrue(TEXT("The next shot has more spread than the first"), SpreadAfterFirst > 0.f);

		AdvanceFrame(Rig.World, .12);
		Rig.HeldItems->PressHeldItemUse();
		Rig.HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("A fast second tap is a separate shot"), Rig.ShotCount, 2);
		const float SpreadAfterSecond = CurrentSpread();
		TestTrue(TEXT("A fast second tap keeps the accumulated spread"), SpreadAfterSecond > SpreadAfterFirst);

		AdvanceFrame(Rig.World, .23);
		TestTrue(TEXT("Spread decreases gradually after the delay"), CurrentSpread() > 0.f && CurrentSpread() < SpreadAfterSecond);
		AdvanceFrame(Rig.World, .31);
		TestEqual(TEXT("A recovered weapon returns to first-shot accuracy"), CurrentSpread(), 0.f);
		Rig.TearDown();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSpreadCollisionAndRecordTest,
	"PADO.Item.Weapon.Spread.CollisionAndFireRecord",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDSpreadCollisionAndRecordTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* World = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("퍼짐 충돌 검증 World를 만든다."), World))
	{
		return false;
	}
	ATPSCharacterBase* Shooter = World->SpawnActor<ATPSCharacterBase>();
	ATPSCharacterBase* Target = World->SpawnActor<ATPSCharacterBase>(FVector(300, 0, 0), FRotator::ZeroRotator);
	AActor* Wall = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("사수를 스폰한다."), Shooter) ||
		!TestNotNull(TEXT("대상을 스폰한다."), Target) || !TestNotNull(TEXT("벽을 스폰한다."), Wall))
	{
		DestroyTestWorld(World);
		return false;
	}
	FVector EyeLocation;
	FRotator EyeRotation;
	Shooter->GetActorEyesViewPoint(EyeLocation, EyeRotation);
	UBoxComponent* Body = NewObject<UBoxComponent>(Target);
	Body->SetBoxExtent(FVector(10, 35, 35));
	Body->SetCollisionProfileName(TEXT("CharacterMesh"));
	Body->SetupAttachment(Target->GetRootComponent());
	Body->RegisterComponent();
	Body->SetWorldLocation(FVector(300, 0, EyeLocation.Z));
	UBoxComponent* WallBox = NewObject<UBoxComponent>(Wall);
	WallBox->SetBoxExtent(FVector(10, 500, 500));
	WallBox->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Wall->SetRootComponent(WallBox);
	WallBox->RegisterComponent();
	WallBox->SetWorldLocation(FVector(500, 0, EyeLocation.Z));
	UPDAimLineTraceTargeting* Targeting = NewObject<UPDAimLineTraceTargeting>();
	Targeting->ShoulderedSpreadHalfAngle = 12.0f;
	Targeting->TraceDistance = 1000.0f;
	FPDActionTargetingContext Context;
	Context.SourceActor = Shooter;
	int32 BodyHits = 0;
	int32 WallHits = 0;
	for (int32 Index = 0; Index < 64; ++Index)
	{
		FPDActionTargetingResult Result;
		Targeting->GatherTargets(Context, Result);
		TestTrue(TEXT("퍼진 탄도 표면에서 멈춘다."), Result.ShotResult.bBlockingHit);
		if (Result.ShotResult.GetActor() == Target)
		{
			++BodyHits;
			TestEqual(TEXT("명중한 발은 대상 하나를 수집한다."), Result.Targets.Num(), 1);
			if (!Result.Targets.IsEmpty())
			{
				TestEqual(TEXT("피해 명중 위치와 연출 탄착점이 같다."),
					Result.Targets[0].HitResult.ImpactPoint, Result.ShotResult.ImpactPoint);
			}
		}
		else
		{
			++WallHits;
			TestTrue(TEXT("몸을 비껴간 발은 뒤의 벽에 맞는다."), Result.ShotResult.GetActor() == Wall);
			TestEqual(TEXT("몸을 빗나간 발은 피해 대상을 수집하지 않는다."), Result.Targets.Num(), 0);
		}
		FPDFireShotTraceStruct Record;
		Record.SetShotResult(Result.ShotResult);
		const FHitResult Restored = Record.MakeShotResult();
		TestEqual(TEXT("서버와 관찰자에게 전달하는 발 기록이 시작점을 유지한다."), Restored.TraceStart, Result.ShotResult.TraceStart);
		TestEqual(TEXT("전달하는 발 기록이 퍼진 탄착점을 유지한다."), Restored.ImpactPoint, Result.ShotResult.ImpactPoint);
	}
	TestTrue(TEXT("일부 발은 겨눈 몸에 맞는다."), BodyHits > 0);
	TestTrue(TEXT("일부 발은 퍼짐으로 몸을 빗나간다."), WallHits > 0);
	// 몸에 맞지 않는 높이에서도 앞 벽을 관통해 뒤 대상으로 가지 않아야 한다.
	WallBox->SetWorldLocation(FVector(200, 0, EyeLocation.Z));
	for (int32 Index = 0; Index < 16; ++Index)
	{
		FPDActionTargetingResult Result;
		Targeting->GatherTargets(Context, Result);
		TestTrue(TEXT("퍼진 탄도 앞 벽에 막힌다."), Result.ShotResult.GetActor() == Wall);
		TestEqual(TEXT("앞 벽 너머에는 피해가 없다."), Result.Targets.Num(), 0);
	}
	DestroyTestWorld(World);
	return true;
}

namespace PDNoiseTests
{
	/** 엔진이 실제로 받은 소음 큐를 읽는다. 청각 틱 전에 발생 횟수와 전달값을 검증한다. */
	TArray<FAINoiseEvent>* GetNoiseEvents(UWorld& World)
	{
		World.CreateAISystem();
		UAIPerceptionSystem* System = UAIPerceptionSystem::GetCurrent(World);
		if (!System) return nullptr;
		const FAISenseID SenseId = System->RegisterSenseClass(UAISense_Hearing::StaticClass());
		const FArrayProperty* SensesProperty = FindFProperty<FArrayProperty>(
			UAIPerceptionSystem::StaticClass(), TEXT("Senses"));
		if (!SensesProperty) return nullptr;
		const auto* Senses = SensesProperty->ContainerPtrToValuePtr<TArray<TObjectPtr<UAISense>>>(System);
		if (!Senses->IsValidIndex(SenseId)) return nullptr;
		UAISense_Hearing* Hearing = Cast<UAISense_Hearing>((*Senses)[SenseId].Get());
		const FArrayProperty* EventsProperty = FindFProperty<FArrayProperty>(
			UAISense_Hearing::StaticClass(), TEXT("NoiseEvents"));
		return Hearing && EventsProperty
			? EventsProperty->ContainerPtrToValuePtr<TArray<FAINoiseEvent>>(Hearing) : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNoiseFragmentValidationTest,
	"PADO.GAS.Fragment.Noise.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDNoiseFragmentValidationTest::RunTest(const FString& Parameters)
{
	UPDReportNoiseFragment* Noise = NewObject<UPDReportNoiseFragment>();
	FString Error;
	TestTrue(TEXT("기본 설정은 유효하다."), Noise->Validate(Error));
	Noise->MaxRange = 0.0f;
	TestTrue(TEXT("거리 0은 AI 자체의 청각 범위를 사용한다."), Noise->Validate(Error));
	Noise->MaxRange = -1.0f;
	TestFalse(TEXT("음수 거리는 거절한다."), Noise->Validate(Error));
	Noise->MaxRange = std::numeric_limits<float>::infinity();
	TestFalse(TEXT("무한대 거리는 거절한다."), Noise->Validate(Error));
	Noise->MaxRange = 1000.0f;
	Noise->Loudness = 0.0f;
	TestFalse(TEXT("소음 크기는 양수여야 한다."), Noise->Validate(Error));
	Noise->Loudness = std::numeric_limits<float>::quiet_NaN();
	TestFalse(TEXT("NaN 크기를 거절한다."), Noise->Validate(Error));
	Noise->Loudness = 1.0f;
	Noise->LocationMode = EPDNoiseLocationMode::HitLocation;
	Noise->SocketName = TEXT("Muzzle");
	TestFalse(TEXT("명중 위치와 소켓을 동시에 사용하지 않는다."), Noise->Validate(Error));
	Noise->SocketName = NAME_None;
	TestTrue(TEXT("명중 위치 설정은 유효하다."), Noise->Validate(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNoiseFragmentLocationAndScopeTest,
	"PADO.GAS.Fragment.Noise.LocationAndScope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDNoiseFragmentLocationAndScopeTest::RunTest(const FString& Parameters)
{
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
	ATPSCharacterBase* Source = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(25, 50, 80)) : nullptr;
	TArray<FAINoiseEvent>* Events = World ? PDNoiseTests::GetNoiseEvents(*World) : nullptr;
	if (!TestNotNull(TEXT("행동한 캐릭터를 만든다."), Source) || !TestNotNull(TEXT("엔진 청각 큐가 있다."), Events))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UPDReportNoiseFragment* Noise = NewObject<UPDReportNoiseFragment>();
	Noise->NoiseTag = TEXT("Test.ActionNoise");
	Noise->Loudness = 1.25f;
	Noise->MaxRange = 1450.0f;
	FPDActionExecutionContext Context;
	Context.SourceActor = Source;
	Context.SourceAbilitySystem = Source->GetAbilitySystemComponent();
	TestTrue(TEXT("탄창과 Ability 인스턴스가 없어도 일반 Action 문맥으로 보고한다."), Noise->Execute(Context));
	if (TestEqual(TEXT("한 번 호출하면 이벤트 하나다."), Events->Num(), 1))
	{
		TestTrue(TEXT("소스 위치에서 발생한다."), Events->Last().NoiseLocation.Equals(Source->GetActorLocation()));
		TestTrue(TEXT("발생자는 행동한 캐릭터다."), Events->Last().Instigator == Source);
		TestEqual(TEXT("크기를 전달한다."), Events->Last().Loudness, 1.25f);
		TestEqual(TEXT("거리를 전달한다."), Events->Last().MaxRange, 1450.0f);
		TestEqual(TEXT("구분 태그를 전달한다."), Events->Last().Tag, FName(TEXT("Test.ActionNoise")));
	}
	for (const EPDActionExecutionScope Scope : { EPDActionExecutionScope::Predicting, EPDActionExecutionScope::PresentationOnly })
	{
		Context.ExecutionScope = Scope;
		TestFalse(TEXT("예측·연출 실행은 소음 Fragment를 선택하지 않는다."), Context.AllowsFragment(*Noise));
		TestFalse(TEXT("직접 호출해도 예측·연출에서 보고하지 않는다."), Noise->Execute(Context));
	}
	TestEqual(TEXT("예측·연출로 이벤트가 늘지 않는다."), Events->Num(), 1);
	Context.ExecutionScope = EPDActionExecutionScope::ResultsOnly;

	AActor* Tool = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("소음 위치를 제공할 원본 액터를 만든다."), Tool))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Tool);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	UStaticMesh* Asset = NewObject<UStaticMesh>(Tool);
	UStaticMeshSocket* Socket = NewObject<UStaticMeshSocket>(Asset);
	Socket->SocketName = TEXT("Emitter");
	Socket->RelativeLocation = FVector(20, -5, 7);
	Asset->Sockets.Add(Socket);
	Tool->SetRootComponent(Mesh);
	Tool->AddInstanceComponent(Mesh);
	Mesh->SetStaticMesh(Asset);
	Mesh->RegisterComponent();
	Tool->SetActorLocation(FVector(200, 300, 400));
	Context.EffectSourceObject = Mesh;
	Noise->LocationMode = EPDNoiseLocationMode::SourceObject;
	Noise->SocketName = TEXT("Emitter");
	TestTrue(TEXT("원본 컴포넌트 소유 액터의 소켓에서 보고한다."), Noise->Execute(Context));
	if (TestEqual(TEXT("소켓 소음은 하나다."), Events->Num(), 2))
	{
		TestTrue(TEXT("원점 대신 소켓의 월드 위치를 사용한다."), Events->Last().NoiseLocation.Equals(FVector(220, 295, 407)));
		TestTrue(TEXT("위치가 달라도 발생자는 소스 캐릭터다."), Events->Last().Instigator == Source);
	}
	Noise->SocketName = TEXT("MissingSocket");
	TestFalse(TEXT("없는 소켓에서 잘못된 위치로 보고하지 않는다."), Noise->Execute(Context));
	Noise->SocketName = NAME_None;
	Noise->LocationMode = EPDNoiseLocationMode::Actor;
	Noise->ApplicationScope = EPDActionScope::Target;
	Context.TargetActor = Tool;
	TestTrue(TEXT("대상 액터 위치에서도 보고한다."), Noise->Execute(Context));
	TestTrue(TEXT("대상 위치를 전달한다."), Events->Last().NoiseLocation.Equals(Tool->GetActorLocation()));
	Noise->LocationMode = EPDNoiseLocationMode::HitLocation;
	TestFalse(TEXT("명중 결과가 없으면 보고하지 않는다."), Noise->Execute(Context));
	Context.bHasHitResult = true;
	Context.HitResult.ImpactPoint = FVector(70, 90, 110);
	TestTrue(TEXT("실제 명중 위치에서 보고한다."), Noise->Execute(Context));
	TestTrue(TEXT("명중 위치를 전달한다."), Events->Last().NoiseLocation.Equals(FVector(70, 90, 110)));
	TestEqual(TEXT("성공한 네 호출만 엔진에 전달했다."), Events->Num(), 4);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDNoiseFragmentFireUsageTest,
	"PADO.Item.Weapon.FireAction.NoiseFragmentUsage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDNoiseFragmentFireUsageTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("소음 Fragment를 비용 뒤에 조립한 무기를 만든다."), Rig.SetUp([](UObject* Outer)
		{
			UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 2, EPDFireMode::SemiAutomatic, 0.2f);
			UPDReportNoiseFragment* Noise = NewObject<UPDReportNoiseFragment>(Weapon->UseAction);
			Noise->NoiseTag = TEXT("Gunshot");
			Weapon->UseAction->ActionHooks[0].Fragments.Add(Noise);
			return Weapon;
		})))
	{
		Rig.TearDown();
		return false;
	}
	TArray<FAINoiseEvent>* Events = PDNoiseTests::GetNoiseEvents(*Rig.World);
	UPDGA_FireAction* Fire = Rig.FindFireAction();
	if (TestNotNull(TEXT("엔진 청각 큐가 있다."), Events) && TestNotNull(TEXT("활성 사격 Action이 있다."), Fire))
	{
		Fire->ProcessShotBatch(Rig.MakeBatch(1, 1, nullptr));
		TestEqual(TEXT("빗나간 발도 소음을 하나 낸다."), Events->Num(), 1);
		TestEqual(TEXT("실제 발사 비용을 소비한다."), Rig.Magazine->GetCurrentMagazineAmmo(), 1);
		FPDFireShotBatchStruct WallShot = Rig.MakeBatch(2, 1, nullptr);
		WallShot.Shots[0].Traces[0].bHasShotResult = true;
		WallShot.Shots[0].Traces[0].bBlockingHit = true;
		Fire->ProcessShotBatch(WallShot);
		TestEqual(TEXT("벽에 맞은 발도 소음을 낸다."), Events->Num(), 2);
		TestEqual(TEXT("마지막 탄을 소비했다."), Rig.Magazine->GetCurrentMagazineAmmo(), 0);
		AddExpectedMessagePlain(TEXT("탄창이 비어 있습니다."), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 1);
		Fire->ProcessShotBatch(Rig.MakeBatch(3, 1, nullptr));
		TestEqual(TEXT("탄약이 없어 비용이 거절된 발은 소음을 내지 않는다."), Events->Num(), 2);
		TestEqual(TEXT("탄약 부족으로 음수가 되지 않는다."), Rig.Magazine->GetCurrentMagazineAmmo(), 0);
	}
	Rig.TearDown();
	return true;
}

namespace PDFireActionTests
{
	/**
	 * 샷건처럼 한 발에 판정 선 8개를 긋는 무기다. 발 시작과 판정 선 단계에 소음을 하나씩
	 * 넣어, 엔진 청각 큐에 쌓인 수로 각 단계가 몇 번 돌았는지 센다.
	 */
	UPDItemDefinition* MakePelletItemDefinition(UObject* Outer, float PelletDamage)
	{
		UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 6, EPDFireMode::SemiAutomatic, 0.8f);
		UPDFireActionDefinition* Action = CastChecked<UPDFireActionDefinition>(Weapon->UseAction);
		Action->PelletsPerShot = 8;
		Action->HeadshotDamageMultiplier = 1.5f;

		UPDReportNoiseFragment* ShotNoise = NewObject<UPDReportNoiseFragment>(Action);
		ShotNoise->NoiseTag = TEXT("Gunshot");
		Action->ActionHooks[0].Fragments.Add(ShotNoise);

		UPDReportNoiseFragment* TraceNoise = NewObject<UPDReportNoiseFragment>(Action);
		TraceNoise->NoiseTag = TEXT("Gunshot");
		FPDActionHookStruct TraceHook;
		TraceHook.HookTag = TAG_PD_ActionHook_OnTrace;
		TraceHook.Fragments.Add(TraceNoise);
		Action->ActionHooks.Add(MoveTemp(TraceHook));

		if (PelletDamage > 0.0f)
		{
			UPDApplyGameplayEffectFragment* Damage = NewObject<UPDApplyGameplayEffectFragment>(Action);
			Damage->EffectRecipe.EffectClass = UPDGE_Damage::StaticClass();
			FPDSetByCallerValueStruct& Value = Damage->EffectRecipe.SetByCallers.AddDefaulted_GetRef();
			Value.DataTag = TAG_PD_Data_Damage;
			Value.Magnitude = PelletDamage;
			FPDActionHookStruct HitHook;
			HitHook.HookTag = TAG_PD_ActionHook_OnExecute;
			HitHook.Fragments.Add(Damage);
			Action->ActionHooks.Add(MoveTemp(HitHook));
		}
		return Weapon;
	}

	/** 판정 선 하나를 대상에 맞힌다. 대상이 없으면 빗나간 선이다. */
	FPDFireShotTraceStruct MakePelletTrace(AActor* Target, FName Bone)
	{
		FPDFireShotTraceStruct Trace;
		if (Target)
		{
			FHitResult Hit(Target, nullptr, Target->GetActorLocation(), FVector::BackwardVector);
			Hit.BoneName = Bone;
			Trace.Hits.Add(FPDFireShotHitStruct::Make(Target, &Hit));
		}
		return Trace;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFireActionPelletLocalTest,
	"PADO.Item.Weapon.FireAction.Pellets.LocalShot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionPelletLocalTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("산탄 8개 무기를 든다."), Rig.SetUp([](UObject* Outer)
		{
			return MakePelletItemDefinition(Outer, 0.0f);
		})))
	{
		Rig.TearDown();
		return false;
	}

	TArray<FAINoiseEvent>* Events = PDNoiseTests::GetNoiseEvents(*Rig.World);
	if (TestNotNull(TEXT("엔진 청각 큐가 있다."), Events))
	{
		// 서버가 조종하는 사수라 쏜 자리에서 바로 서버 처리까지 한다.
		Rig.HeldItems->PressHeldItemUse();
		Rig.HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("방아쇠 한 번은 발사 신호(반동) 한 번이다."), Rig.ShotCount, 1);
		TestEqual(TEXT("산탄 8개를 쏴도 탄창에서는 1발만 준다."), Rig.Magazine->GetCurrentMagazineAmmo(), 5);
		TestEqual(TEXT("발 시작은 한 번, 판정 선 단계는 산탄마다 돈다(1+8)."), Events->Num(), 9);
	}
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFireActionPelletServerTest,
	"PADO.Item.Weapon.FireAction.Pellets.ServerDamage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionPelletServerTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("산탄당 피해 12인 산탄 8개 무기를 든다."), Rig.SetUp([](UObject* Outer)
		{
			return MakePelletItemDefinition(Outer, 12.0f);
		})))
	{
		Rig.TearDown();
		return false;
	}

	TArray<FAINoiseEvent>* Events = PDNoiseTests::GetNoiseEvents(*Rig.World);
	UPDGA_FireAction* Fire = Rig.FindFireAction();
	if (!TestNotNull(TEXT("엔진 청각 큐가 있다."), Events) || !TestNotNull(TEXT("서버 사격을 찾는다."), Fire))
	{
		Rig.TearDown();
		return false;
	}

	int32 ShotIndex = 1;
	int32 TargetIndex = 0;
	auto SpawnTarget = [&](float BodyArmorGrade) -> UAbilitySystemComponent*
	{
		ATPSCharacterBase* Target = PDCharacterTestUtils::SpawnPlayerCharacter(
			Rig.World, FVector(300.0f + 150.0f * TargetIndex++, 0, 0));
		if (!Target)
		{
			return nullptr;
		}
		Target->GetAbilitySystemComponent()->SetNumericAttributeBase(
			UPDCombatAttributeSet::GetBodyArmorGradeAttribute(), BodyArmorGrade);
		return Target->GetAbilitySystemComponent();
	};
	auto MakeShot = [&](TArray<FPDFireShotTraceStruct>&& Traces)
	{
		FPDFireShotBatchStruct Batch = Rig.MakeBatch(ShotIndex++, 1, nullptr);
		Batch.Shots[0].Traces = MoveTemp(Traces);
		return Batch;
	};
	auto Health = [](const UAbilitySystemComponent* ASC)
	{
		return ASC->GetNumericAttribute(UPDHealthAttributeSet::GetHealthAttribute());
	};

	// 몸통 2개, 머리 1개, 빗나감 5개다.
	if (UAbilitySystemComponent* Target = SpawnTarget(0.0f))
	{
		AActor* Actor = Target->GetAvatarActor();
		TArray<FPDFireShotTraceStruct> Traces = {
			MakePelletTrace(Actor, TEXT("spine_03")), MakePelletTrace(Actor, TEXT("upperarm_l")),
			MakePelletTrace(Actor, TEXT("head")) };
		for (int32 Miss = 0; Miss < 5; ++Miss)
		{
			Traces.Add(MakePelletTrace(nullptr, NAME_None));
		}
		Fire->ProcessShotBatch(MakeShot(MoveTemp(Traces)));
		TestEqual(TEXT("산탄마다 부위 배율로 따로 피해를 준다(12+12+12×1.5)."), Health(Target), 58.0f);
		TestEqual(TEXT("서버도 한 발에 탄 1발만 쓴다."), Rig.Magazine->GetCurrentMagazineAmmo(), 5);
		TestEqual(TEXT("서버의 발 시작은 한 번, 판정 선 단계는 8번이다."), Events->Num(), 9);
	}

	if (UAbilitySystemComponent* Target = SpawnTarget(1.0f))
	{
		AActor* Actor = Target->GetAvatarActor();
		// 명중 결과는 펠릿마다 하나다. 피해 알림도 펠릿마다 자기 피해량과 방어 횟수를 담는다.
		TArray<TPair<float, int32>> PelletEvents;
		const UPDHealthAttributeSet* HealthSet = Target->GetSet<UPDHealthAttributeSet>();
		const FDelegateHandle Handle = HealthSet->OnDamaged.AddLambda([&PelletEvents](const FPDDamageEvent& Event)
		{
			PelletEvents.Emplace(Event.Damage, Event.ArmorReductionSteps);
		});
		Fire->ProcessShotBatch(MakeShot({
			MakePelletTrace(Actor, TEXT("spine_03")), MakePelletTrace(Actor, TEXT("spine_03")),
			MakePelletTrace(Actor, TEXT("thigh_r")) }));
		HealthSet->OnDamaged.Remove(Handle);
		TestEqual(TEXT("산탄마다 조끼 1단계로 절반이 된다(12/2×3)."), Health(Target), 82.0f);
		TestEqual(TEXT("맞은 펠릿마다 피해 알림이 하나씩 나간다."), PelletEvents.Num(), 3);
		for (const TPair<float, int32>& PelletEvent : PelletEvents)
		{
			TestEqual(TEXT("펠릿 피해 알림은 그 펠릿의 방어 후 피해다."), PelletEvent.Key, 6.0f);
			TestEqual(TEXT("펠릿마다 방어구에 막힌 것으로 알린다."), PelletEvent.Value, 1);
		}
	}

	if (UAbilitySystemComponent* Target = SpawnTarget(0.0f))
	{
		AActor* Actor = Target->GetAvatarActor();
		TArray<FPDFireShotTraceStruct> Traces;
		for (int32 Pellet = 0; Pellet < 10; ++Pellet)
		{
			Traces.Add(MakePelletTrace(Actor, TEXT("spine_03")));
		}
		Fire->ProcessShotBatch(MakeShot(MoveTemp(Traces)));
		TestEqual(TEXT("정의의 산탄 수(8)보다 많이 온 판정 선은 버린다(12×8)."), Health(Target), 4.0f);
	}

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFireActionPelletValidationTest,
	"PADO.Item.Weapon.FireAction.Pellets.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionPelletValidationTest::RunTest(const FString& Parameters)
{
	UPDFireActionDefinition* Action = NewObject<UPDFireActionDefinition>();
	Action->ActionTargeting = NewObject<UPDAimLineTraceTargeting>(Action);
	UPDExecuteGameplayCueFragment* Tracer = NewObject<UPDExecuteGameplayCueFragment>(Action);
	Tracer->CueTag = FGameplayTag::RequestGameplayTag(TEXT("GameplayCue.Weapon.AssaultRifle.Tracer"), false);
	Tracer->ApplicationScope = EPDActionScope::Source;
	Tracer->bPlayAtShotEnd = true;
	FPDActionHookStruct Hook;
	Hook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
	Hook.Fragments.Add(Tracer);
	Action->ActionHooks.Add(MoveTemp(Hook));

	FString Error;
	TestTrue(TEXT("산탄 1개면 OnExecuteStart가 이번 발 결과를 받는다."), Action->ValidateWithActionContract(Error));
	Action->PelletsPerShot = 8;
	TestFalse(TEXT("산탄 2개 이상이면 OnExecuteStart의 탄착 연출을 거부한다."), Action->ValidateWithActionContract(Error));
	Action->ActionHooks[0].HookTag = TAG_PD_ActionHook_OnTrace;
	TestTrue(TEXT("산탄의 탄착 연출은 OnTrace에 둔다."), Action->ValidateWithActionContract(Error));
	Action->PelletsPerShot = 0;
	TestFalse(TEXT("산탄 수는 1 이상이다."), Action->ValidateWithActionContract(Error));

	UPDSingleActionDefinition* Single = NewObject<UPDSingleActionDefinition>();
	Single->ActionTargeting = NewObject<UPDAimLineTraceTargeting>(Single);
	UPDExecuteGameplayCueFragment* SingleTracer = NewObject<UPDExecuteGameplayCueFragment>(Single);
	SingleTracer->CueTag = Tracer->CueTag;
	SingleTracer->ApplicationScope = EPDActionScope::Source;
	FPDActionHookStruct SingleHook;
	SingleHook.HookTag = TAG_PD_ActionHook_OnExecuteStart;
	SingleHook.Fragments.Add(SingleTracer);
	Single->ActionHooks.Add(MoveTemp(SingleHook));
	TestTrue(TEXT("단발 행동은 OnExecuteStart에서 이번 발 결과를 쓴다."), Single->ValidateWithActionContract(Error));
	Single->ActionHooks[0].HookTag = TAG_PD_ActionHook_OnTrace;
	TestFalse(TEXT("OnTrace는 Fire Action에만 있다."), Single->ValidateWithActionContract(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFireActionShotMontageTest,
	"PADO.Item.Weapon.FireAction.ShotMontage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionShotMontageTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	// 샘플 마네킹 메시와 같은 스켈레톤의 몽타주다. 재생되는지만 본다.
	USkeletalMesh* MannequinMesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr,
		TEXT("/Game/Characters/Mannequins/Anims/Pistol/MM_Pistol_Fire_Montage.MM_Pistol_Fire_Montage"));
	if (!TestNotNull(TEXT("마네킹 메시를 불러온다."), MannequinMesh) ||
		!TestNotNull(TEXT("발사 몽타주를 불러온다."), Montage))
	{
		return false;
	}

	UPDItemDefinition* Definition = nullptr;
	FFireRig Rig;
	if (!TestTrue(TEXT("단발 총을 든다."), Rig.SetUp([&Definition](UObject* Outer)
		{
			Definition = MakeFireItemDefinition(Outer, 30, EPDFireMode::SemiAutomatic, 0.1f);
			return Definition;
		})))
	{
		Rig.TearDown();
		return false;
	}

	UPDFireActionDefinition* Action = Cast<UPDFireActionDefinition>(Definition->UseAction.Get());
	USkeletalMeshComponent* Body = Rig.Holder->GetMesh();
	Body->SetSkeletalMesh(MannequinMesh);
	Body->SetAnimInstanceClass(UAnimInstance::StaticClass());
	UAnimInstance* Anim = Body->GetAnimInstance();
	if (!TestNotNull(TEXT("Fire Action 정의가 있다."), Action) ||
		!TestNotNull(TEXT("든 사람 메시에 애니메이션 인스턴스가 있다."), Anim))
	{
		Rig.TearDown();
		return false;
	}

	// 칸이 비어 있으면 지금처럼 발만 나가고 아무것도 재생하지 않는다.
	Rig.HeldItems->PressHeldItemUse();
	Rig.HeldItems->ReleaseHeldItemUse();
	TestEqual(TEXT("빈 칸으로도 발은 나간다."), Rig.ShotCount, 1);
	TestFalse(TEXT("사용 몽타주가 비어 있으면 재생하지 않는다."), Anim->IsAnyMontagePlaying());

	// 관찰자는 발 묶음을 받아 같은 연출 함수로 재생한다.
	Action->ActionMontage.Montage = Montage;
	UPDGA_FireAction::PresentShotBatch(
		Rig.Holder->GetAbilitySystemComponent(),
		Rig.MakeBatch(2, 1, nullptr));
	TestTrue(TEXT("관찰자 경로는 발마다 사용 몽타주를 재생한다."), Anim->Montage_IsPlaying(Montage));

	// 쏜 머신은 서버를 기다리지 않고 쏜 순간 재생한다. 새 인스턴스로 앞의 재생을 지운다.
	Body->SetAnimInstanceClass(nullptr);
	Body->SetAnimInstanceClass(UAnimInstance::StaticClass());
	Anim = Body->GetAnimInstance();
	if (!TestNotNull(TEXT("새 애니메이션 인스턴스가 있다."), Anim))
	{
		Rig.TearDown();
		return false;
	}
	TestFalse(TEXT("새 인스턴스는 아무것도 재생하지 않는다."), Anim->IsAnyMontagePlaying());
	AdvanceFrames(Rig.World, Frame60, 12);
	Rig.HeldItems->PressHeldItemUse();
	Rig.HeldItems->ReleaseHeldItemUse();
	TestEqual(TEXT("발 간격이 지나 두 번째 발이 나간다."), Rig.ShotCount, 2);
	TestTrue(TEXT("쏜 머신은 발마다 사용 몽타주를 재생한다."), Anim->Montage_IsPlaying(Montage));
	Rig.TearDown();

	// 발마다 연출로만 재생하므로 역경직이 늦출 Action Montage 태스크가 없다.
	UPDFireActionDefinition* Checked = NewObject<UPDFireActionDefinition>();
	Checked->ActionTargeting = NewObject<UPDAimLineTraceTargeting>(Checked);
	Checked->ActionMontage.Montage = Montage;
	FString Error;
	TestTrue(TEXT("총에도 사용 몽타주를 넣을 수 있다."), Checked->ValidateWithActionContract(Error));
	FPDActionHookStruct HitLagHook;
	HitLagHook.HookTag = TAG_PD_ActionHook_OnFirstHit;
	HitLagHook.Fragments.Add(NewObject<UPDApplyMontageHitLagFragment>(Checked));
	Checked->ActionHooks.Add(MoveTemp(HitLagHook));
	TestFalse(TEXT("총은 역경직을 쓸 수 없다."), Checked->ValidateWithActionContract(Error));
	TestTrue(TEXT("거절 이유는 발마다 재생하는 사용 몽타주다."), Error.Contains(TEXT("Fire Action은 사용 몽타주")));
	return true;
}

namespace PDItemDrawTests
{
	/** 이 시각에 Draw Complete 노티파이를 찍은 꺼내기 Trait을 넣는다. 준비 시각만 쓰므로 재생은 하지 않는다. */
	UPDItemDrawTrait* AddDrawTrait(UPDItemDefinition& Definition, float ReadyTime)
	{
		UPDItemDrawTrait* Trait = NewObject<UPDItemDrawTrait>(&Definition);
		UAnimMontage* Montage = NewObject<UAnimMontage>(Trait);
		FAnimNotifyEvent& Ready = Montage->Notifies.AddDefaulted_GetRef();
		Ready.Notify = NewObject<UPDAnimNotify_DrawComplete>(Montage);
		Ready.SetTime(ReadyTime);
		Trait->DrawMontage = Montage;
		Definition.Traits.Add(Trait);
		return Trait;
	}

	/** 다른 액터에서 복제되는 아이템 상태가 아직 안 온 클라이언트를 흉내 낸다. */
	void SetItemState(APDWorldItemActor& Item, EPDWorldItemState State)
	{
		FStructProperty* Property = FindFProperty<FStructProperty>(APDWorldItemActor::StaticClass(), TEXT("RuntimeState"));
		Property->ContainerPtrToValuePtr<FPDWorldItemRuntimeState>(&Item)->State = State;
	}

	/** 늦게 받은 클라이언트처럼 꺼내기 시각을 받고 RepNotify를 부른다. */
	void ReceiveDraw(UPDHeldItemComponent& Hand, float StartServerTime, float ReadyServerTime)
	{
		FStructProperty* Property = FindFProperty<FStructProperty>(UPDHeldItemComponent::StaticClass(), TEXT("HeldItemDraw"));
		FPDHeldItemDrawStruct* Draw = Property->ContainerPtrToValuePtr<FPDHeldItemDrawStruct>(&Hand);
		Draw->StartServerTime = StartServerTime;
		Draw->ReadyServerTime = ReadyServerTime;
		Hand.ProcessEvent(Hand.FindFunctionChecked(TEXT("OnRep_HeldItemDraw")), nullptr);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDItemDrawReadyTimeTest,
	"PADO.Item.Draw.ReadyTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDItemDrawReadyTimeTest::RunTest(const FString& Parameters)
{
	UPDItemDefinition* Definition = NewObject<UPDItemDefinition>();
	const UPDItemDrawTrait* Marked = PDItemDrawTests::AddDrawTrait(*Definition, 0.3f);
	TestEqual(TEXT("노티파이가 있으면 그 시각에 준비된다."), Marked->GetReadyTime(), 0.3f, 0.001f);

	UPDItemDrawTrait* Empty = NewObject<UPDItemDrawTrait>();
	TestEqual(TEXT("몽타주가 없으면 바로 준비된다."), Empty->GetReadyTime(), 0.0f);

	UAnimMontage* Unmarked = LoadObject<UAnimMontage>(nullptr,
		TEXT("/Game/Characters/Mannequins/Anims/Pistol/MM_Pistol_Fire_Montage.MM_Pistol_Fire_Montage"));
	if (TestNotNull(TEXT("노티파이 없는 몽타주를 불러온다."), Unmarked))
	{
		Empty->DrawMontage = Unmarked;
		TestEqual(TEXT("노티파이가 없으면 몽타주 끝에 준비된다."), Empty->GetReadyTime(), Unmarked->GetPlayLength(), 0.001f);
	}

	// 재장전도 같은 계산을 쓴다. 꺼내기 노티파이는 충전 시각이 아니다.
	UPDItemMagazineTrait* Magazine = NewObject<UPDItemMagazineTrait>();
	Magazine->ReloadMontage = NewObject<UAnimMontage>(Magazine);
	FAnimNotifyEvent& DrawMark = Magazine->ReloadMontage->Notifies.AddDefaulted_GetRef();
	DrawMark.Notify = NewObject<UPDAnimNotify_DrawComplete>(Magazine->ReloadMontage);
	DrawMark.SetTime(0.4f);
	FAnimNotifyEvent& Complete = Magazine->ReloadMontage->Notifies.AddDefaulted_GetRef();
	Complete.Notify = NewObject<UPDAnimNotify_ReloadComplete>(Magazine->ReloadMontage);
	Complete.SetTime(1.5f);
	TestEqual(TEXT("재장전 충전은 Reload Complete 시각이다."), Magazine->GetReloadCompleteTime(), 1.5f, 0.001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDItemDrawFireTest,
	"PADO.Item.Draw.FireBlockedUntilReady",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDItemDrawFireTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("0.5초 꺼내기가 있는 연사 총을 든다."), Rig.SetUp([](UObject* Outer)
		{
			UPDItemDefinition* Definition = MakeFireItemDefinition(Outer, 30, EPDFireMode::Automatic, 0.1f);
			PDItemDrawTests::AddDrawTrait(*Definition, 0.5f);
			return Definition;
		})))
	{
		Rig.TearDown();
		return false;
	}

	TestFalse(TEXT("든 순간은 꺼내는 중이다."), Rig.HeldItems->IsReadyToUse(Rig.Weapon));
	Rig.HeldItems->PressHeldItemUse();
	TestEqual(TEXT("꺼내는 중에 누르면 쏘지 않는다."), Rig.ShotCount, 0);
	AdvanceFrames(Rig.World, Frame60, 18);
	TestEqual(TEXT("꺼내는 동안은 누르고 있어도 쏘지 않는다."), Rig.ShotCount, 0);
	TestEqual(TEXT("꺼내는 동안 탄약이 줄지 않는다."), Rig.Magazine->GetCurrentMagazineAmmo(), 30);
	AdvanceFrames(Rig.World, Frame60, 15);
	TestTrue(TEXT("꺼내기가 끝나면 쓸 수 있다."), Rig.HeldItems->IsReadyToUse(Rig.Weapon));
	TestTrue(TEXT("누르고 있던 연사는 꺼내기가 끝나면 이어서 쏜다."), Rig.ShotCount > 0);
	Rig.HeldItems->ReleaseHeldItemUse();

	// 아이템 상태는 손과 다른 액터에서 복제된다. 손이 먼저 와도 아이템이 Held가 아니면 준비 전이다.
	PDItemDrawTests::SetItemState(*Rig.Weapon, EPDWorldItemState::World);
	TestFalse(TEXT("아이템 상태가 아직 Held가 아니면 준비 전이다."), Rig.HeldItems->IsReadyToUse(Rig.Weapon));
	PDItemDrawTests::SetItemState(*Rig.Weapon, EPDWorldItemState::Held);
	TestTrue(TEXT("아이템 상태가 오면 준비된다."), Rig.HeldItems->IsReadyToUse(Rig.Weapon));
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDItemDrawUseTest,
	"PADO.Item.Draw.UseBlockedUntilReady",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDItemDrawUseTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("0.5초 꺼내기가 있는 단발 사용 아이템을 든다."), Rig.SetUp([](UObject* Outer)
		{
			UPDItemDefinition* Definition = PDWeaponSystemTests::MakeMagazineItemDefinition(Outer, 5, false);
			PDItemDrawTests::AddDrawTrait(*Definition, 0.5f);
			return Definition;
		})))
	{
		Rig.TearDown();
		return false;
	}

	// 활성화가 곧 사용인 행동은 꺼내는 동안 시작하지 않는다.
	Rig.HeldItems->PressHeldItemUse();
	Rig.HeldItems->ReleaseHeldItemUse();
	TestEqual(TEXT("꺼내는 동안 단발 사용은 시작하지 않는다."), Rig.ShotCount, 0);
	TestEqual(TEXT("꺼내는 동안 탄약이 줄지 않는다."), Rig.Magazine->GetCurrentMagazineAmmo(), 5);
	AdvanceFrames(Rig.World, Frame60, 36);
	Rig.HeldItems->PressHeldItemUse();
	Rig.HeldItems->ReleaseHeldItemUse();
	TestEqual(TEXT("꺼내기 뒤에는 사용한다."), Rig.ShotCount, 1);
	TestEqual(TEXT("사용하면 탄약이 준다."), Rig.Magazine->GetCurrentMagazineAmmo(), 4);
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDItemDrawReloadTest,
	"PADO.Item.Draw.ReloadBlockedUntilReady",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDItemDrawReloadTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	// 손 재장전은 아이템 인터페이스(Execute_, ProcessEvent)를 지난다. 액터 초기화를 안 한 World에서는
	// AActor::ProcessEvent가 호출을 건너뛰므로 실제 게임처럼 초기화한 World를 쓴다.
	FWorldContext* WorldContext = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(WorldContext);
	ATPSCharacterBase* Holder = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World) : nullptr;
	UPDItemDefinition* Definition = MakeFireItemDefinition(GetTransientPackage(), 30, EPDFireMode::Automatic, 0.1f);
	PDItemDrawTests::AddDrawTrait(*Definition, 0.5f);
	APDWorldItemActor* Gun = World ? World->SpawnActor<APDWorldItemActor>() : nullptr;
	if (!TestNotNull(TEXT("든 사람을 만든다."), Holder) || !TestTrue(TEXT("손 소켓을 구성한다."), ConfigureHolderSocket(Holder)) ||
		!TestNotNull(TEXT("총을 만든다."), Gun) || !TestTrue(TEXT("총을 초기화한다."), Gun->InitializeItem(Definition)))
	{
		DestroyTestWorld(World);
		return false;
	}
	Gun->DispatchBeginPlay();

	// 재장전할 탄이 비어 있게 3발로 든다.
	UPDWeaponMagazineComponent* Magazine = Gun->GetMagazineComponent();
	UPDHeldItemComponent* Hand = Holder->GetHeldItemComponent();
	TestTrue(TEXT("탄창을 3발로 둔다."), Magazine->InitializeMagazineWithAmmo(3, FGameplayTag()));
	TestTrue(TEXT("0.5초 꺼내기가 있는 총을 든다."), Hand->TryPickUp(Gun));
	TestFalse(TEXT("꺼내는 동안 재장전하지 않는다."), Hand->TryReloadHeldItem());
	TestEqual(TEXT("재장전이 시작되지 않아 탄약이 그대로다."), Magazine->GetCurrentMagazineAmmo(), 3);
	AdvanceFrames(World, Frame60, 36);
	TestTrue(TEXT("꺼내기 뒤에는 재장전한다."), Hand->TryReloadHeldItem());
	TestEqual(TEXT("몽타주 없는 재장전은 바로 채운다."), Magazine->GetCurrentMagazineAmmo(), 30);
	DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDFireActionItemMeshAnimationTest,
	"PADO.Item.Weapon.FireAction.ItemMeshAnimation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFireActionItemMeshAnimationTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	// 샷건 팩의 총 메시와 같은 스켈레톤의 발사 애니다. 장전 부품이 움직인다.
	USkeletalMesh* GunMesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Shotgun_87/Meshes/SKM_Shotgun_87.SKM_Shotgun_87"));
	UAnimSequenceBase* GunFire = LoadObject<UAnimSequenceBase>(nullptr,
		TEXT("/Game/Shotgun_87/Animations/Gun/A_Fire_Hip.A_Fire_Hip"));
	if (!TestNotNull(TEXT("총 메시를 불러온다."), GunMesh) || !TestNotNull(TEXT("총 발사 애니를 불러온다."), GunFire))
	{
		return false;
	}

	// 발 시작 Hook에 넣는다. 애니를 비우면 아무것도 하지 않는다.
	auto MakeGun = [](UObject* Outer, USkeletalMesh* Mesh, UAnimSequenceBase* Animation)
	{
		UPDItemDefinition* Definition = MakeFireItemDefinition(Outer, 30, EPDFireMode::SemiAutomatic, 0.1f);
		if (Mesh)
		{
			Definition->Presentation.StaticMesh = nullptr;
			Definition->Presentation.SkeletalMesh = Mesh;
		}
		UPDFireActionDefinition* Action = Cast<UPDFireActionDefinition>(Definition->UseAction.Get());
		UPDPlayItemMeshAnimationFragment* Fragment = NewObject<UPDPlayItemMeshAnimationFragment>(Action);
		Fragment->Animation = Animation;
		Action->ActionHooks[0].Fragments.Add(Fragment);
		return Definition;
	};

	FFireRig Rig;
	if (!TestTrue(TEXT("총 메시 애니가 있는 총을 든다."), Rig.SetUp([&](UObject* Outer)
		{
			return MakeGun(Outer, GunMesh, GunFire);
		})))
	{
		Rig.TearDown();
		return false;
	}

	USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Rig.Weapon->GetItemMesh());
	if (!TestNotNull(TEXT("총은 스켈레탈 메시를 쓴다."), Mesh))
	{
		Rig.TearDown();
		return false;
	}

	// 쏜 머신은 쏜 순간 재생한다.
	Rig.HeldItems->PressHeldItemUse();
	Rig.HeldItems->ReleaseHeldItemUse();
	TestEqual(TEXT("한 발 쏜다."), Rig.ShotCount, 1);
	UAnimSingleNodeInstance* GunAnim = Mesh->GetSingleNodeInstance();
	TestTrue(TEXT("쏜 머신은 총 메시에 발사 애니를 재생한다."),
		GunAnim && GunAnim->GetAnimationAsset() == GunFire && GunAnim->IsPlaying());

	// 관찰자는 발 묶음을 받아 같은 발 연출로 재생한다.
	Mesh->Stop();
	TestFalse(TEXT("멈춘 상태에서 관찰자 경로를 본다."), GunAnim && GunAnim->IsPlaying());
	UPDGA_FireAction::PresentShotBatch(Rig.Holder->GetAbilitySystemComponent(), Rig.MakeBatch(2, 1, nullptr));
	GunAnim = Mesh->GetSingleNodeInstance();
	TestTrue(TEXT("관찰자 경로도 총 메시에 발사 애니를 재생한다."),
		GunAnim && GunAnim->GetAnimationAsset() == GunFire && GunAnim->IsPlaying());
	Rig.TearDown();

	// 스태틱 메시 총과 빈 칸은 재생할 것이 없다. 발은 그대로 나간다.
	FFireRig StaticRig;
	if (TestTrue(TEXT("스태틱 메시 총을 든다."), StaticRig.SetUp([&](UObject* Outer)
		{
			return MakeGun(Outer, nullptr, GunFire);
		})))
	{
		StaticRig.HeldItems->PressHeldItemUse();
		StaticRig.HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("스태틱 메시 총도 쏜다."), StaticRig.ShotCount, 1);
	}
	StaticRig.TearDown();

	FFireRig EmptyRig;
	if (TestTrue(TEXT("애니를 비운 총을 든다."), EmptyRig.SetUp([&](UObject* Outer)
		{
			return MakeGun(Outer, GunMesh, nullptr);
		})))
	{
		EmptyRig.HeldItems->PressHeldItemUse();
		EmptyRig.HeldItems->ReleaseHeldItemUse();
		TestEqual(TEXT("애니를 비워도 쏜다."), EmptyRig.ShotCount, 1);
		const USkeletalMeshComponent* EmptyMesh = Cast<USkeletalMeshComponent>(EmptyRig.Weapon->GetItemMesh());
		TestTrue(TEXT("애니를 비우면 총 메시에 재생하지 않는다."), EmptyMesh && !EmptyMesh->GetSingleNodeInstance());
	}
	EmptyRig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDItemDrawSwitchTest,
	"PADO.Item.Draw.SwitchRestartsDraw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDItemDrawSwitchTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("0.5초 꺼내기가 있는 총을 든다."), Rig.SetUp([](UObject* Outer)
		{
			UPDItemDefinition* Definition = MakeFireItemDefinition(Outer, 30, EPDFireMode::Automatic, 0.1f);
			PDItemDrawTests::AddDrawTrait(*Definition, 0.5f);
			return Definition;
		})))
	{
		Rig.TearDown();
		return false;
	}

	AdvanceFrames(Rig.World, Frame60, 18);
	UPDItemDefinition* SecondDefinition = MakeFireItemDefinition(Rig.World, 30, EPDFireMode::Automatic, 0.1f);
	PDItemDrawTests::AddDrawTrait(*SecondDefinition, 0.5f);
	APDWorldItemActor* Second = Rig.World->SpawnActor<APDWorldItemActor>();
	if (!TestNotNull(TEXT("두 번째 총을 만든다."), Second) ||
		!TestTrue(TEXT("두 번째 총을 초기화한다."), Second->InitializeItem(SecondDefinition)))
	{
		Rig.TearDown();
		return false;
	}
	Second->DispatchBeginPlay();

	// 꺼내는 도중에 바꾸면 새 아이템의 꺼내기가 처음부터 시작된다.
	TestTrue(TEXT("꺼내는 도중에 내려놓는다."), Rig.HeldItems->DropHeldItem(FTransform::Identity));
	TestTrue(TEXT("바로 다른 총을 든다."), Rig.HeldItems->TryPickUp(Second));
	AdvanceFrames(Rig.World, Frame60, 18);
	TestFalse(TEXT("처음 총이 준비될 시각에도 새 총은 꺼내는 중이다."), Rig.HeldItems->IsReadyToUse(Second));
	TestFalse(TEXT("내려놓은 총은 쓸 수 없다."), Rig.HeldItems->IsReadyToUse(Rig.Weapon));
	AdvanceFrames(Rig.World, Frame60, 15);
	TestTrue(TEXT("새 총은 자기 꺼내기가 끝나면 준비된다."), Rig.HeldItems->IsReadyToUse(Second));
	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDItemDrawPresentationTest,
	"PADO.Item.Draw.Presentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDItemDrawPresentationTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	USkeletalMesh* MannequinMesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr,
		TEXT("/Game/Characters/Mannequins/Anims/Pistol/MM_Pistol_Fire_Montage.MM_Pistol_Fire_Montage"));
	if (!TestNotNull(TEXT("마네킹 메시를 불러온다."), MannequinMesh) ||
		!TestNotNull(TEXT("꺼내기로 쓸 몽타주를 불러온다."), Montage))
	{
		return false;
	}

	FWorldContext* WorldContext = nullptr;
	UWorld* World = CreateTestWorld(WorldContext);
	ATPSCharacterBase* Holder = World ? PDCharacterTestUtils::SpawnPlayerCharacter(World) : nullptr;
	if (!TestNotNull(TEXT("든 사람을 만든다."), Holder) || !TestTrue(TEXT("손 소켓을 구성한다."), ConfigureHolderSocket(Holder)))
	{
		DestroyTestWorld(World);
		return false;
	}

	// 꺼내기는 줍는 순간 시작하므로 애니메이션 인스턴스를 먼저 만든다.
	USkeletalMeshComponent* Body = Holder->GetMesh();
	Body->SetSkeletalMesh(MannequinMesh);
	Body->SetAnimInstanceClass(UAnimInstance::StaticClass());
	UAnimInstance* Anim = Body->GetAnimInstance();
	UPDItemDefinition* Definition = MakeFireItemDefinition(World, 30, EPDFireMode::Automatic, 0.1f);
	UPDItemDrawTrait* Trait = NewObject<UPDItemDrawTrait>(Definition);
	Trait->DrawMontage = Montage;
	Definition->Traits.Add(Trait);
	APDWorldItemActor* Weapon = World->SpawnActor<APDWorldItemActor>();
	UPDHeldItemComponent* Hand = Holder->GetHeldItemComponent();
	if (!TestNotNull(TEXT("애니메이션 인스턴스가 있다."), Anim) || !TestNotNull(TEXT("총을 만든다."), Weapon) ||
		!TestTrue(TEXT("총을 초기화한다."), Weapon->InitializeItem(Definition)))
	{
		DestroyTestWorld(World);
		return false;
	}
	Weapon->DispatchBeginPlay();

	TestTrue(TEXT("총을 든다."), Hand->TryPickUp(Weapon));
	TestTrue(TEXT("든 순간 꺼내기 몽타주를 재생한다."), Anim->Montage_IsPlaying(Montage));
	TestFalse(TEXT("노티파이가 없으면 몽타주가 끝나야 준비된다."), Hand->IsReadyToUse(Weapon));

	// 늦게 받은 클라이언트: 이미 끝난 꺼내기는 재생하지 않고, 진행 중이면 지난 만큼 건너뛴다.
	const float Now = World->GetTimeSeconds();
	PDItemDrawTests::ReceiveDraw(*Hand, Now - 10.0f, Now - 10.0f + Montage->GetPlayLength());
	TestFalse(TEXT("이미 끝난 꺼내기는 재생하지 않는다."), Anim->Montage_IsPlaying(Montage));
	TestTrue(TEXT("이미 끝난 꺼내기는 준비됐다."), Hand->IsReadyToUse(Weapon));
	PDItemDrawTests::ReceiveDraw(*Hand, Now - 0.2f, Now - 0.2f + Montage->GetPlayLength());
	TestTrue(TEXT("진행 중인 꺼내기는 재생한다."), Anim->Montage_IsPlaying(Montage));
	TestEqual(TEXT("지난 만큼 건너뛴다."), Anim->Montage_GetPosition(Montage), 0.2f, 0.01f);

	// 기절하면 꺼내기 모션을 멈춘다.
	FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))
		->SetPropertyValue_InContainer(Holder->GetHealthComponent(), true);
	UAbilitySystemComponent* AbilitySystem = Holder->GetAbilitySystemComponent();
	UPDGE_Damage::ApplyDamage(*AbilitySystem, *AbilitySystem, 1000.0f, Holder);
	TestTrue(TEXT("빈사가 된다."), Holder->GetHealthComponent()->IsDowned());
	TestFalse(TEXT("기절하면 꺼내기 모션을 멈춘다."), Anim->Montage_IsPlaying(Montage));
	TestTrue(TEXT("손 아이템은 그대로다."), Hand->GetHeldItem() == Weapon);

	TestTrue(TEXT("총을 내려놓는다."), Hand->DropHeldItem(FTransform::Identity));
	DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDWeaponReloadResearchTest,
	"PADO.Item.Weapon.Magazine.ReloadResearch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDWeaponReloadResearchTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	ATPSCharacterBase* Holder = TestWorld ? PDCharacterTestUtils::SpawnPlayerCharacter(TestWorld) : nullptr;
	APDWorldItemActor* Weapon = TestWorld ? TestWorld->SpawnActor<APDWorldItemActor>() : nullptr;
	if (!TestNotNull(TEXT("Holder를 스폰한다."), Holder) || !TestNotNull(TEXT("Weapon을 스폰한다."), Weapon))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	TestTrue(TEXT("Holder 손 소켓을 구성한다."), ConfigureHolderSocket(Holder));
	UPDItemDefinition* Definition = MakeMagazineItemDefinition(Weapon, 5, false);
	const FGameplayTag GunCategory = FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Gun"));
	Definition->ItemTags.AddTag(GunCategory);
	TestTrue(TEXT("Weapon을 초기화한다."), Weapon->InitializeItem(Definition));
	Weapon->DispatchBeginPlay();
	TestTrue(TEXT("Holder가 Weapon을 줍는다."), Holder->GetHeldItemComponent()->TryPickUp(Weapon));

	// 충전 알림 2초, 재생 속도 2배인 몽타주다. 연구가 없으면 1초 걸린다.
	UPDItemMagazineTrait* MagazineTrait = const_cast<UPDItemMagazineTrait*>(Definition->FindTrait<UPDItemMagazineTrait>());
	UAnimMontage* Montage = NewObject<UAnimMontage>(Definition);
	FAnimNotifyEvent& Complete = Montage->Notifies.AddDefaulted_GetRef();
	Complete.Notify = NewObject<UPDAnimNotify_ReloadComplete>(Montage);
	Complete.SetTime(2.0f);
	MagazineTrait->ReloadMontage = Montage;
	MagazineTrait->ReloadSpeed = 2.0f;
	UPDWeaponMagazineComponent* Magazine = Weapon->GetMagazineComponent();
	UAbilitySystemComponent* AbilitySystem = Holder->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("Magazine Component가 있다."), Magazine) || !TestNotNull(TEXT("Holder ASC가 있다."), AbilitySystem))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	TestEqual(TEXT("연구가 없으면 충전 시각 ÷ 재생 속도다."), Magazine->ResolveReloadDuration(*MagazineTrait), 1.0f, 0.001f);
	// 재장전 연구 5단계(-0.35초)다. 든 사람의 속성을 읽는다.
	AbilitySystem->SetNumericAttributeBase(UPDCombatAttributeSet::GetReloadTimeReductionAttribute(), 0.35f);
	TestEqual(TEXT("든 사람의 연구만큼 짧아진다."), Magazine->ResolveReloadDuration(*MagazineTrait), 0.65f, 0.001f);
	AbilitySystem->SetNumericAttributeBase(UPDCombatAttributeSet::GetReloadTimeReductionAttribute(), 5.0f);
	TestEqual(TEXT("아무리 줄어도 규칙 에셋 하한 0.1초다."), Magazine->ResolveReloadDuration(*MagazineTrait), 0.1f, 0.001f);
	Definition->ItemTags.RemoveTag(GunCategory);
	TestEqual(TEXT("총 분류가 없으면 재장전 연구를 받지 않는다."), Magazine->ResolveReloadDuration(*MagazineTrait), 1.0f, 0.001f);
	Definition->ItemTags.AddTag(GunCategory);
	TestTrue(TEXT("Weapon을 드롭한다."), Holder->GetHeldItemComponent()->DropHeldItem(FTransform::Identity));
	TestEqual(TEXT("든 사람이 없으면 연구를 받지 않는다."), Magazine->ResolveReloadDuration(*MagazineTrait), 1.0f, 0.001f);
	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDAimTraceViewInsideBodyTest,
	"PADO.Item.Weapon.ShotResult.ViewInsideBodyStartsAtView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAimTraceViewInsideBodyTest::RunTest(const FString& Parameters)
{
	using namespace PDWeaponSystemTests;
	FWorldContext* WorldContext = nullptr;
	UWorld* TestWorld = CreateTestWorld(WorldContext);
	if (!TestNotNull(TEXT("판정 검증용 World를 만든다."), TestWorld))
	{
		return false;
	}

	// 1인칭 조준처럼 시점이 사수의 몸 안에 있고 아래를 본다. 컨트롤러가 없으면 사수는
	// 눈높이에서 Actor 방향으로 쏜다. 기울인 캡슐이 눈을 감싸도록 반지름을 넓힌다.
	ATPSCharacterBase* Shooter = TestWorld->SpawnActor<ATPSCharacterBase>(
		FVector::ZeroVector,
		FRotator(-45.0f, 0.0f, 0.0f));
	ATPSCharacterBase* Target = TestWorld->SpawnActor<ATPSCharacterBase>(
		FVector(1000.0f, 0.0f, 0.0f),
		FRotator::ZeroRotator);
	UBoxComponent* Body = Target ? NewObject<UBoxComponent>(Target) : nullptr;
	UPDAimLineTraceTargeting* Targeting =
		NewObject<UPDAimLineTraceTargeting>(GetTransientPackage());
	if (!TestNotNull(TEXT("사수를 스폰한다."), Shooter) ||
		!TestNotNull(TEXT("대상을 스폰한다."), Target) ||
		!TestNotNull(TEXT("대상 몸체를 만든다."), Body))
	{
		DestroyTestWorld(TestWorld);
		return false;
	}
	Shooter->GetCapsuleComponent()->SetCapsuleSize(80.0f, 90.0f);
	Targeting->TraceDistance = 1000.0f;
	Targeting->ShoulderedSpreadHalfAngle = 0.0f;
	Targeting->AimingSpreadHalfAngle = 0.0f;

	FVector EyeLocation;
	FRotator EyeRotation;
	Shooter->GetActorEyesViewPoint(EyeLocation, EyeRotation);
	const FVector Direction = EyeRotation.Vector();
	TestTrue(TEXT("시점이 아래를 본다."), Direction.Z < -0.5);
	// 몸 깊이만큼 앞당기는 3인칭 규칙이면 시작점이 눈에서 약 45cm 앞으로 밀려 이 몸체를 지나친다.
	TestTrue(TEXT("3인칭 규칙이면 시작점이 몸체보다 앞이다."),
		FVector::DotProduct(Shooter->GetActorLocation() - EyeLocation, Direction) > 30.0);

	Body->SetBoxExtent(FVector(5.0f, 20.0f, 20.0f));
	Body->SetCollisionProfileName(TEXT("CharacterMesh"));
	Body->SetupAttachment(Target->GetRootComponent());
	Body->RegisterComponent();
	Body->SetWorldLocation(EyeLocation + Direction * 20.0f);

	FPDActionTargetingContext Context;
	Context.SourceActor = Shooter;
	FPDActionTargetingResult Result;
	Targeting->GatherTargets(Context, Result);
	TestEqual(TEXT("탄은 시점(카메라 위치)에서 시작한다."),
		Result.ShotResult.TraceStart, EyeLocation, 0.01);
	TestEqual(TEXT("눈앞 20cm의 대상을 맞힌다."), Result.Targets.Num(), 1);
	TestTrue(TEXT("맞은 곳은 그 몸체다."),
		Result.Targets.Num() == 1 && Result.Targets[0].HitResult.GetComponent() == Body);
	TestTrue(TEXT("탄은 화면 중앙(시선) 방향으로 나간다."),
		FVector::DotProduct((Result.ShotResult.TraceEnd - Result.ShotResult.TraceStart).GetSafeNormal(), Direction) > 0.9999);

	DestroyTestWorld(TestWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDAimTraceShotObstructionTest,
	"PADO.Item.Weapon.ShotResult.ObstructionBeforeAimPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDAimTraceShotObstructionTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("총구 소켓이 있는 총과 사수를 준비한다."), Rig.SetUp([](UObject* Outer)
	{
		UPDItemDefinition* Weapon = MakeFireItemDefinition(Outer, 5, EPDFireMode::SemiAutomatic, 0.2f);
		UPDAimLineTraceTargeting* Trace = NewObject<UPDAimLineTraceTargeting>(Weapon->UseAction);
		// 견착은 총구에서, 조준은 시점에서 쏜다. 표시와 실제 발사를 비교하려고 퍼짐을 끈다.
		Trace->OriginByAimState.Add(EPDAimState::Shouldered, EPDAimTraceOrigin::ItemSocket);
		Trace->TraceDistance = 2000.0f;
		Trace->ShoulderedSpreadHalfAngle = 0.0f;
		Trace->AimingSpreadHalfAngle = 0.0f;
		Weapon->UseAction->ActionTargeting = Trace;
		UStaticMeshSocket* Muzzle = NewObject<UStaticMeshSocket>(Weapon->Presentation.StaticMesh);
		Muzzle->SocketName = TEXT("Muzzle");
		Muzzle->RelativeLocation = FVector(60.0f, 0.0f, 0.0f);
		Weapon->Presentation.StaticMesh->Sockets.Add(Muzzle);
		return Weapon;
	})))
	{
		Rig.TearDown();
		return false;
	}
	UPDAimLineTraceTargeting* Targeting = CastChecked<UPDAimLineTraceTargeting>(
		Rig.Weapon->GetItemDefinition()->UseAction->ActionTargeting);

	FVector Eye;
	FRotator EyeRotation;
	PDViewPoint::GetActorViewPoint(*Rig.Holder, Eye, EyeRotation);
	const FRotationMatrix EyeAxes(EyeRotation);
	const FVector Forward = EyeAxes.GetScaledAxis(EAxis::X);

	// 총을 시선 오른쪽 아래에 시선과 나란히 둔다. 총구는 시선에서 벗어나 있다.
	UMeshComponent* Mesh = Rig.Weapon->GetItemMesh();
	Mesh->SetWorldLocationAndRotation(
		Eye + EyeAxes.GetScaledAxis(EAxis::Y) * 20.0f - EyeAxes.GetScaledAxis(EAxis::Z) * 15.0f,
		EyeRotation);
	const FVector Muzzle = Mesh->GetSocketLocation(TEXT("Muzzle"));
	TestTrue(TEXT("총구는 시점보다 앞에 있다."), FVector::DotProduct(Muzzle - Eye, Forward) > 30.0);

	const auto SpawnBox = [&Rig, &EyeRotation](const FVector& Location, const FVector& Extent)
	{
		AActor* Actor = Rig.World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Box->RegisterComponent();
		Box->SetWorldLocationAndRotation(Location, EyeRotation);
		return Box;
	};

	// 시선 앞 8m에 겨눌 벽을 세운다. 벽 두께의 절반이 5cm라 조준점은 795cm 앞이다.
	SpawnBox(Eye + Forward * 800.0f, FVector(5.0f, 400.0f, 400.0f));
	const FVector AimPoint = Eye + Forward * 795.0f;

	FPDActionTargetingContext Context;
	Context.SourceActor = Rig.Holder;
	Context.SourceObject = Rig.Weapon->GetAbilitySourceComponent();
	FHitResult Obstruction;
	TestFalse(TEXT("탄이 겨눈 벽까지 닿으면 가림이 아니다."), Targeting->FindShotObstruction(Context, Obstruction));

	// 총구에서 조준점으로 가는 선 위 1m 지점에 작은 엄폐물을 둔다. 시선은 막지 않는다.
	const FVector CoverPoint = Muzzle + (AimPoint - Muzzle).GetSafeNormal() * 100.0f;
	TestTrue(TEXT("엄폐물은 시선에서 떨어져 있다."), FMath::PointDistToLine(CoverPoint, Forward, Eye) > 12.0f);
	UBoxComponent* Cover = SpawnBox(CoverPoint, FVector(4.0f));
	if (TestTrue(TEXT("총구와 조준점 사이의 엄폐물을 가림으로 찾는다."), Targeting->FindShotObstruction(Context, Obstruction)))
	{
		TestTrue(TEXT("탄을 막은 것은 그 엄폐물이다."), Obstruction.GetComponent() == Cover);
		TestTrue(TEXT("막힌 곳은 엄폐물 표면이다."), FVector::Dist(Obstruction.ImpactPoint, CoverPoint) < 8.0);

		FPDActionTargetingResult Shot;
		Targeting->GatherTargets(Context, Shot);
		TestTrue(TEXT("실제 발사도 같은 엄폐물에서 멈춘다."), Shot.ShotResult.GetComponent() == Cover);
		TestTrue(TEXT("표시한 곳과 실제 탄착이 같다."), Shot.ShotResult.ImpactPoint.Equals(Obstruction.ImpactPoint, 0.1));
	}

	Rig.Holder->SetAimState(EPDAimState::Aiming);
	TestEqual(TEXT("조준한다."), Rig.Holder->GetAimState(), EPDAimState::Aiming);
	TestFalse(TEXT("시점에서 쏘는 조준 단계에는 가림이 없다."), Targeting->FindShotObstruction(Context, Obstruction));
	Rig.Holder->SetAimState(EPDAimState::Shouldered);

	Cover->SetCollisionProfileName(TEXT("CharacterMesh"));
	TestFalse(TEXT("대상에 먼저 맞으면 가림이 아니라 명중이다."), Targeting->FindShotObstruction(Context, Obstruction));
	Cover->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	TestTrue(TEXT("대상이 아니면 다시 가림이다."), Targeting->FindShotObstruction(Context, Obstruction));

	Targeting->bRequireUnobstructedPath = false;
	TestFalse(TEXT("가림을 보지 않는 설정이면 탄이 지나가므로 가림이 없다."), Targeting->FindShotObstruction(Context, Obstruction));

	Rig.TearDown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDReloadLeavesAimingTest,
	"PADO.Item.Weapon.Aim.ReloadLeavesAiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDReloadLeavesAimingTest::RunTest(const FString& Parameters)
{
	using namespace PDFireActionTests;
	FFireRig Rig;
	if (!TestTrue(TEXT("탄창이 있는 총과 사수를 준비한다."), Rig.SetUp([](UObject* Outer)
	{
		return MakeFireItemDefinition(Outer, 5, EPDFireMode::SemiAutomatic, 0.2f);
	})))
	{
		Rig.TearDown();
		return false;
	}

	Rig.Holder->SetAimState(EPDAimState::Aiming);
	TestEqual(TEXT("조준한다."), Rig.Holder->GetAimState(), EPDAimState::Aiming);
	TestFalse(TEXT("재장전 전에는 재장전 중이 아니다."), Rig.Holder->IsHeldItemReloading());

	// 소유 클라이언트처럼 요청한 순간부터 재장전 중으로 본다.
	Rig.Magazine->MarkReloadRequested();
	TestTrue(TEXT("재장전을 요청하면 재장전 중이다."), Rig.Holder->IsHeldItemReloading());
	Rig.Holder->Tick(0.0f);
	TestEqual(TEXT("조준 중 재장전하면 평상시로 돌아간다."), Rig.Holder->GetAimState(), EPDAimState::Idle);

	Rig.Holder->ToggleAiming();
	TestEqual(TEXT("재장전 중에는 조준하지 않는다."), Rig.Holder->GetAimState(), EPDAimState::Idle);
	Rig.Holder->StartShouldering();
	TestEqual(TEXT("재장전 중에도 견착은 한다."), Rig.Holder->GetAimState(), EPDAimState::Shouldered);
	Rig.Holder->Tick(0.0f);
	TestEqual(TEXT("재장전은 견착을 풀지 않는다."), Rig.Holder->GetAimState(), EPDAimState::Shouldered);
	Rig.Holder->StopShouldering();

	Rig.Magazine->ClearReloadRequest();
	Rig.Holder->Tick(0.0f);
	TestEqual(TEXT("재장전이 끝나도 다시 조준하지 않는다."), Rig.Holder->GetAimState(), EPDAimState::Idle);
	Rig.Holder->ToggleAiming();
	TestEqual(TEXT("재장전이 끝나면 다시 조준할 수 있다."), Rig.Holder->GetAimState(), EPDAimState::Aiming);

	Rig.TearDown();
	return true;
}

#endif
