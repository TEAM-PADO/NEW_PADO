#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace PDPersonalBaseProfileTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_BaseMaterial, "Test.Profile.Base.Material");

	/** 실제 맵·사용자 슬롯 대신 기존 시험 월드와 인벤토리를 사용하고 설정은 시험 종료에 복원합니다. */
	struct FContext
	{
		FWorldContext* WorldContext = nullptr;
		UWorld* World = PDTestWorldUtils::CreateTestWorld(WorldContext);
		APDPlayerController* Controller = World ? World->SpawnActor<APDPlayerController>() : nullptr;
		APDPlayerState* Player = PDCharacterTestUtils::SpawnPlayerState(World);
		UPDInventoryComponent* Inventory = Player ? Player->GetInventoryComponent() : nullptr;
		TStrongObjectPtr<UPDItemCatalog> Catalog{NewObject<UPDItemCatalog>()};
		/** LocalPlayer는 Engine 소유 객체이므로 기본 Package를 Outer로 사용하지 않습니다. */
		TStrongObjectPtr<ULocalPlayer> LocalPlayer{NewObject<ULocalPlayer>(GEngine)};
		UPDGameFlowSettings* Settings = GetMutableDefault<UPDGameFlowSettings>();
		TSoftObjectPtr<UWorld> PreviousBaseMap = Settings->PersonalBaseMap;

		FContext()
		{
			Settings->PersonalBaseMap = TSoftObjectPtr<UWorld>(World);
			if (Controller)
			{
				Controller->PlayerState = Player;
				Controller->Player = LocalPlayer.Get();
			}
			UPDItemDefinition* Definition = NewObject<UPDItemDefinition>(Catalog.Get());
			Definition->ItemId = TAG_BaseMaterial;
			Definition->MaxStackSize = 20;
			Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
			FString Error;
			Catalog->Initialize({Definition}, Error);
			if (Inventory)
			{
				Inventory->SetCatalogOverride(Catalog.Get());
			}
		}

		~FContext()
		{
			Settings->PersonalBaseMap = PreviousBaseMap;
			PDTestWorldUtils::DestroyTestWorld(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDPersonalBaseProfileRestoreTest, "PADO.Core.ProfileSync.PersonalBaseRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 신규 기본 물품·실패 후 빈 결과·지연 초기화·중복 호출·새 PlayerState와 최신 캐시 복원을 검증합니다. */
bool FPDPersonalBaseProfileRestoreTest::RunTest(const FString& Parameters)
{
	using namespace PDPersonalBaseProfileTests;
	FContext Context;
	if (!TestNotNull(TEXT("거점 Controller"), Context.Controller)
		|| !TestNotNull(TEXT("거점 인벤토리"), Context.Inventory))
	{
		return false;
	}
	FString Error;
	FPDProfileData NewProfile;
	NewProfile.ProfileId = FGuid::NewGuid();
	NewProfile.ProfileRevision = 1;
	Context.Inventory->ServerCreateItem(TAG_BaseMaterial, 2);
	const int32 DefaultRevision = Context.Inventory->GetRevision();
	TestTrue(TEXT("신규 프로필은 기본 인벤토리 유지"), Context.Controller->TryRestorePersonalBaseInventory(NewProfile, Error));
	TestEqual(TEXT("기본 휴대품 수량 유지"), Context.Inventory->CountByItemId(TAG_BaseMaterial), 2);
	TestEqual(TEXT("신규 빈 스냅샷을 적용해 Revision을 변경하지 않음"), Context.Inventory->GetRevision(), DefaultRevision);

	FPDProfileData SavedProfile;
	SavedProfile.ProfileId = FGuid::NewGuid();
	SavedProfile.ProfileRevision = 4;
	SavedProfile.bHasItemSnapshot = true;
	FPDItemContainerEntry Carried;
	Carried.SlotIndex = 0;
	Carried.Item = FPDItemInstance::MakeNew(TAG_BaseMaterial, 5);
	SavedProfile.Items.Inventory.Add(Carried);
	FPDItemContainerEntry Stashed = Carried;
	Stashed.Item = FPDItemInstance::MakeNew(TAG_BaseMaterial, 3);
	SavedProfile.Items.Stash.Add(Stashed);
	TestTrue(TEXT("기존 복원 API로 저장 휴대품·창고 적용"), Context.Controller->TryRestorePersonalBaseInventory(SavedProfile, Error));
	TestEqual(TEXT("저장된 휴대품 수량"), Context.Inventory->CountByItemId(TAG_BaseMaterial), 5);
	TestEqual(TEXT("창고 인스턴스 ID 유지"), Context.Inventory->MakeSnapshot().Stash[0].Item.InstanceId, Stashed.Item.InstanceId);
	const int32 AppliedRevision = Context.Inventory->GetRevision();
	TestTrue(TEXT("같은 초기화 반복은 성공한 기존 상태 유지"), Context.Controller->TryRestorePersonalBaseInventory(SavedProfile, Error));
	TestEqual(TEXT("중복 호출은 인벤토리 Revision을 올리지 않음"), Context.Inventory->GetRevision(), AppliedRevision);
	Context.Inventory->ServerCreateItem(TAG_BaseMaterial, 1);
	Context.Controller->TryRestorePersonalBaseInventory(SavedProfile, Error);
	TestEqual(TEXT("중복 호출이 거점에서 변경한 수량을 되돌리지 않음"), Context.Inventory->CountByItemId(TAG_BaseMaterial), 6);

	FPDProfileData FailedProfile = SavedProfile;
	++FailedProfile.ProfileRevision;
	FailedProfile.Items = UPDProfileSubsystem::MakeFailedRaidSnapshot(SavedProfile.Items);
	TestTrue(TEXT("실패로 확정된 빈 스냅샷도 실제 적용"), Context.Controller->TryRestorePersonalBaseInventory(FailedProfile, Error));
	TestTrue(TEXT("신규 프로필과 달리 확정된 빈 휴대품은 비움"), Context.Inventory->GetEntries().IsEmpty());
	TestEqual(TEXT("실패 후 창고 유지"), Context.Inventory->MakeSnapshot().Stash[0].Item.InstanceId, Stashed.Item.InstanceId);

	APDPlayerState* NextPlayer = PDCharacterTestUtils::SpawnPlayerState(Context.World);
	if (!TestNotNull(TEXT("다음 거점의 새 PlayerState"), NextPlayer)) { return false; }
	UPDInventoryComponent* NextInventory = NextPlayer->GetInventoryComponent();
	Context.Controller->PlayerState = nullptr;
	TestFalse(TEXT("PlayerState 준비 전에는 대기"), Context.Controller->TryRestorePersonalBaseInventory(SavedProfile, Error));
	TestTrue(TEXT("준비 대기는 영구 검증 오류가 아님"), Error.IsEmpty());
	Context.Controller->PlayerState = NextPlayer;
	TestFalse(TEXT("카탈로그 준비 전에는 복원 대기"), Context.Controller->TryRestorePersonalBaseInventory(SavedProfile, Error));
	TestTrue(TEXT("카탈로그 대기를 성공으로 기록하지 않음"), Error.IsEmpty());
	NextInventory->SetCatalogOverride(Context.Catalog.Get());
	TestTrue(TEXT("같은 프로필도 새 인벤토리에는 복원"), Context.Controller->TryRestorePersonalBaseInventory(SavedProfile, Error));
	TestEqual(TEXT("새 PlayerState에서 휴대품 복원"), NextInventory->CountByItemId(TAG_BaseMaterial), 5);

	FPDProfileData Invalid = SavedProfile;
	++Invalid.ProfileRevision;
	Invalid.Items.Version = -1;
	const int32 BeforeFailure = NextInventory->GetRevision();
	TestFalse(TEXT("잘못된 스냅샷은 기존 API가 거절"), Context.Controller->TryRestorePersonalBaseInventory(Invalid, Error));
	TestFalse(TEXT("검증 거절 사유 제공"), Error.IsEmpty());
	TestEqual(TEXT("검증 실패는 실제 인벤토리 유지"), NextInventory->GetRevision(), BeforeFailure);
	Invalid.Items = SavedProfile.Items;
	TestTrue(TEXT("실패한 복원을 완료로 기록하지 않아 수정된 결과는 적용 가능"), Context.Controller->TryRestorePersonalBaseInventory(Invalid, Error));
	Invalid.ActiveRaidId = FGuid::NewGuid();
	TestFalse(TEXT("미완료 출격 기록을 정리하기 전에 거점 휴대품 복구하지 않음"), Context.Controller->TryRestorePersonalBaseInventory(Invalid, Error));
	Context.Controller->QueuePersonalBaseProfileRestore();
	const FTimerHandle QueuedRestore = Context.Controller->PersonalBaseRestoreTimer;
	TestTrue(TEXT("여러 초기화 이벤트를 다음 Tick의 복원으로 예약"), QueuedRestore.IsValid());
	Context.Controller->QueuePersonalBaseProfileRestore();
	TestTrue(TEXT("중복 이벤트는 새 타이머를 만들지 않음"), QueuedRestore == Context.Controller->PersonalBaseRestoreTimer);
	Context.Controller->EndPlay(EEndPlayReason::LevelTransition);
	TestFalse(TEXT("맵 종료 시 예약 제거"), Context.Controller->PersonalBaseRestoreTimer.IsValid());
	FByteProperty* RoleProperty = FindFProperty<FByteProperty>(AActor::StaticClass(), TEXT("Role"));
	if (TestNotNull(TEXT("권한 거절 시험용 Role 속성"), RoleProperty))
	{
		RoleProperty->SetPropertyValue_InContainer(Context.Controller, ROLE_SimulatedProxy);
		TestFalse(TEXT("클라이언트 권한에서는 로컬 프로필 적용 거절"), Context.Controller->TryRestorePersonalBaseInventory(SavedProfile, Error));
		RoleProperty->SetPropertyValue_InContainer(Context.Controller, ROLE_Authority);
	}
	Context.Settings->PersonalBaseMap.Reset();
	TestFalse(TEXT("거점 맵 미지정은 복원 대상 아님"), Context.Controller->IsPersonalBaseProfileWorld());
	Context.Settings->PersonalBaseMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/Tests/OtherMap.OtherMap")));
	TestFalse(TEXT("정거장·레이드 등 다른 맵에는 거점 복원하지 않음"), Context.Controller->TryRestorePersonalBaseInventory(SavedProfile, Error));
	return true;
}

#endif
