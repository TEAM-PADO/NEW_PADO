#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/Profile/PDSessionProfileSubsystem.h"
#include "Character/PDPlayerState.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/StrongObjectPtr.h"

namespace PDProfileSyncTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ProfileMaterial, "Test.Profile.Material");

	/** 기존 플레이어 테스트 유틸리티로 서버 인벤토리를 생성합니다. */
	struct FContext
	{
		FWorldContext* WorldContext = nullptr;
		UWorld* World = nullptr;
		TStrongObjectPtr<UGameInstance> Instance;
		TStrongObjectPtr<UPDSessionProfileSubsystem> Server;
		TStrongObjectPtr<UPDProfileSubsystem> Local;
		UPDInventoryComponent* Inventory = nullptr;
		UPDItemCatalog* Catalog = nullptr;

		FContext() : Instance(NewObject<UGameInstance>()),
			Server(NewObject<UPDSessionProfileSubsystem>(Instance.Get())), Local(NewObject<UPDProfileSubsystem>(Instance.Get()))
		{
			World = PDTestWorldUtils::CreateTestWorld(WorldContext);
			APDPlayerState* State = PDCharacterTestUtils::SpawnPlayerState(World);
			Inventory = State ? State->GetInventoryComponent() : nullptr;
			UPDItemDefinition* Definition = NewObject<UPDItemDefinition>();
			Definition->ItemId = TAG_ProfileMaterial;
			Definition->MaxStackSize = 20;
			Definition->Weight = 0.5f;
			Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
			Catalog = NewObject<UPDItemCatalog>();
			FString Error;
			Catalog->Initialize({Definition}, Error);
			if (Inventory)
			{
				Inventory->SetCatalogOverride(Catalog);
			}
			Server->ResetSession();
		}

		~FContext() { PDTestWorldUtils::DestroyTestWorld(World); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDSessionProfileRestoreTest, "PADO.Core.ProfileSync.RuntimeRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 신규 프로필 시작 물품 유지, 중복 제출의 덮어쓰기 방지와 새 PlayerState 복원을 검증합니다. */
bool FPDSessionProfileRestoreTest::RunTest(const FString& Parameters)
{
	using namespace PDProfileSyncTests;
	FContext Context;
	if (!TestNotNull(TEXT("서버 인벤토리"), Context.Inventory))
	{
		return false;
	}
	FString Error;
	TestEqual(TEXT("시작 물품 생성"), Context.Inventory->ServerCreateItem(TAG_ProfileMaterial, 3), EPDItemContainerResult::Success);
	FPDPersonalItemSnapshot InitialItems = Context.Inventory->MakeSnapshot();
	FPDItemContainerEntry& Protected = InitialItems.SafePocket.AddDefaulted_GetRef();
	Protected.SlotIndex = 0;
	Protected.Item = FPDItemInstance::MakeNew(TAG_ProfileMaterial, 6);
	const FPDItemInstance ProtectedItem = Protected.Item;
	TestTrue(TEXT("기존 복원 API로 시험 안전주머니 구성"), Context.Inventory->ServerApplySnapshot(InitialItems, Error));
	FPDProfileData Profile;
	Profile.ProfileId = FGuid::NewGuid();
	Profile.ProfileRevision = 1;
	Profile.NPCProgress.Money = 900;
	Profile.NPCProgress.Revision = 7;
	Profile.NPCProgress.AcceptedQuests = {TEXT("Quest_Test")};
	Profile.LastSelectedAbility = TEXT("Ability_TestSelection");
	Profile.ClothingPreset = TEXT("Black");
	TestTrue(TEXT("신규 프로필 등록"), Context.Server->RegisterProfile(TEXT("OwnerA"), Profile, Context.Inventory, Error));
	TestEqual(TEXT("신규 프로필이 시작 물품을 지우지 않음"), Context.Inventory->CountByItemId(TAG_ProfileMaterial), 3);
	Profile.bHasItemSnapshot = true;
	Profile.NPCProgress.Money = 99999;
	TestTrue(TEXT("같은 프로필의 재제출은 멱등 처리"), Context.Server->RegisterProfile(TEXT("OwnerA"), Profile, Context.Inventory, Error));
	TestEqual(TEXT("재제출한 빈 스냅샷이 서버 물품을 지우지 않음"), Context.Inventory->CountByItemId(TAG_ProfileMaterial), 3);
	TestTrue(TEXT("중복 제출이 현재 안전주머니를 지우지 않음"), Context.Inventory->GetSafePocket().FindBySlot(0)
		&& *Context.Inventory->GetSafePocket().FindBySlot(0) == ProtectedItem);
	TestEqual(TEXT("재제출은 서버 NPC 진행을 덮지 않음"), Context.Server->FindProfile(TEXT("OwnerA"))->RuntimeNPCProgress.Money, int64(900));
	Profile.ProfileId = FGuid::NewGuid();
	TestFalse(TEXT("세션 중 프로필 교체 거절"), Context.Server->RegisterProfile(TEXT("OwnerA"), Profile, Context.Inventory, Error));
	TestEqual(TEXT("세션 중 물품 추가"), Context.Inventory->ServerCreateItem(TAG_ProfileMaterial, 2), EPDItemContainerResult::Success);
	TestTrue(TEXT("여행 직전 런타임 갱신"), Context.Server->CaptureRuntime(TEXT("OwnerA"), Context.Inventory, Error));
	APDPlayerState* NextState = PDCharacterTestUtils::SpawnPlayerState(Context.World);
	UPDInventoryComponent* NextInventory = NextState ? NextState->GetInventoryComponent() : nullptr;
	if (TestNotNull(TEXT("새 PlayerState 인벤토리"), NextInventory))
	{
		NextInventory->SetCatalogOverride(Context.Catalog);
		TestTrue(TEXT("기존 복원 API로 새 상태 복원"), Context.Server->RestoreRuntime(TEXT("OwnerA"), NextInventory, Error));
		TestEqual(TEXT("여행 직전 수량 보존"), NextInventory->CountByItemId(TAG_ProfileMaterial), 5);
		TestTrue(TEXT("새 PlayerState에 안전주머니 ID·수량 복원"), NextInventory->GetSafePocket().FindBySlot(0)
			&& *NextInventory->GetSafePocket().FindBySlot(0) == ProtectedItem);
	}
	FPDProfileCheckpoint ProgressCheckpoint;
	TestTrue(TEXT("개인 진행이 포함된 기존 체크포인트 생성"), Context.Server->CreateCheckpoint(TEXT("OwnerA"), Context.Inventory, ProgressCheckpoint, Error));
	TestEqual(TEXT("물품 갱신·맵 복원 후에도 NPC 재화 유지"), ProgressCheckpoint.NPCProgress.Money, int64(900));
	TestTrue(TEXT("기존 체크포인트에 안전주머니 포함"), ProgressCheckpoint.Items.SafePocket.Num() == 1
		&& ProgressCheckpoint.Items.SafePocket[0].Item == ProtectedItem);
	TestEqual(TEXT("NPC 개정을 프로필 개정으로 치환하지 않음"), ProgressCheckpoint.NPCProgress.Revision, int64(7));
	TestTrue(TEXT("수락 의뢰가 체크포인트에 유지"), ProgressCheckpoint.NPCProgress.AcceptedQuests.Contains(TEXT("Quest_Test")));
	TestEqual(TEXT("능력 선택 체크포인트 유지"), ProgressCheckpoint.LastSelectedAbility, FName(TEXT("Ability_TestSelection")));
	TestEqual(TEXT("구형 세트에서 복원한 상의"), ProgressCheckpoint.Clothing.Upper, FName(TEXT("Black")));
	TestEqual(TEXT("구형 세트에서 복원한 하의"), ProgressCheckpoint.Clothing.Lower, FName(TEXT("Black")));
	FPDClothingSelection Clothes;
	Clothes.Upper = TEXT("Blue");
	Clothes.Lower = TEXT("Beige");
	Clothes.Mask = TEXT("Green");
	Clothes.Gloves = TEXT("Red");
	FPDProfileCheckpoint ClothingCheckpoint;
	TestFalse(TEXT("저장 중 의상 요청은 앞선 결과를 덮어쓰지 않음"),
		Context.Server->CreateClothingCheckpoint(TEXT("OwnerA"), Context.Inventory, Clothes, ClothingCheckpoint, Error));
	TestEqual(TEXT("저장 대기 중 기존 선택 보존"), Context.Server->FindProfile(TEXT("OwnerA"))->Clothing.Upper, FName(TEXT("Black")));
	TestTrue(TEXT("앞선 저장 확인"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), ProgressCheckpoint.ResultId, true, 2, FString()));
	TestTrue(TEXT("의상 체크포인트 생성"),
		Context.Server->CreateClothingCheckpoint(TEXT("OwnerA"), Context.Inventory, Clothes, ClothingCheckpoint, Error));
	TestTrue(TEXT("네 부위 선택을 체크포인트에 포함"), ClothingCheckpoint.Clothing == Clothes);
	Context.Server->ResetSession();
	TestNull(TEXT("세션 파기 시 캐시 초기화"), Context.Server->FindProfile(TEXT("OwnerA")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDProfileCheckpointAckTest, "PADO.Core.ProfileSync.CheckpointAcknowledgement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 다른 소유자 및 결과 응답을 거절하고, 실패·중복·오래된 성공 응답의 상태 전이를 검증합니다. */
bool FPDProfileCheckpointAckTest::RunTest(const FString& Parameters)
{
	PDProfileSyncTests::FContext Context;
	FString Error;
	FPDProfileData Profile;
	Profile.ProfileId = FGuid::NewGuid();
	Profile.ProfileRevision = 4;
	TestTrue(TEXT("서버 등록"), Context.Server->RegisterProfile(TEXT("OwnerA"), Profile, Context.Inventory, Error));
	FPDProfileCheckpoint Checkpoint;
	TestTrue(TEXT("첫 저장 결과 확정"), Context.Server->CreateCheckpoint(TEXT("OwnerA"), Context.Inventory, Checkpoint, Error));
	TestFalse(TEXT("다른 참가자의 응답 거절"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerB"), Checkpoint.ResultId, true, 5, TEXT("")));
	TestFalse(TEXT("다른 결과 ID 거절"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), FGuid::NewGuid(), true, 5, TEXT("")));
	TestFalse(TEXT("이전 Revision의 성공 거절"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), Checkpoint.ResultId, true, 4, TEXT("")));
	TestTrue(TEXT("실패 결과 수신"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), Checkpoint.ResultId, false, 0, TEXT("시험 실패")));
	TestTrue(TEXT("실패 후 미완료 유지"), Context.Server->FindProfile(TEXT("OwnerA"))->HasUnfinishedCheckpoint());
	FPDProfileCheckpoint Next;
	TestFalse(TEXT("미완료 결과가 있으면 새 결과 거절"), Context.Server->CreateCheckpoint(TEXT("OwnerA"), Context.Inventory, Next, Error));
	TestFalse(TEXT("미완료 저장 중 여행 캐시 갱신 거절"), Context.Server->CaptureRuntime(TEXT("OwnerA"), Context.Inventory, Error));
	TestEqual(TEXT("귀환 직전 최신 물품 변경"), Context.Inventory->ServerCreateItem(PDProfileSyncTests::TAG_ProfileMaterial, 2), EPDItemContainerResult::Success);
	TestTrue(TEXT("레이드 귀환은 미완료 저장 중에도 최신 런타임 보관"),
		Context.Server->CaptureRuntimeForRaidReturn(TEXT("OwnerA"), Context.Inventory, Error));
	const FPDSessionPlayerProfile* Returning = Context.Server->FindProfile(TEXT("OwnerA"));
	TestTrue(TEXT("귀환 캐시 보관으로 저장 성공을 조작하지 않음"), Returning->HasUnfinishedCheckpoint());
	TestEqual(TEXT("기존 결과 ID 유지"), Returning->Checkpoint.ResultId, Checkpoint.ResultId);
	TestTrue(TEXT("기존 파일 저장 사본은 변경하지 않음"), Returning->Checkpoint.Items.Inventory.IsEmpty());
	APDPlayerState* ReturnedState = PDCharacterTestUtils::SpawnPlayerState(Context.World);
	UPDInventoryComponent* ReturnedInventory = ReturnedState ? ReturnedState->GetInventoryComponent() : nullptr;
	if (TestNotNull(TEXT("귀환 후 새 인벤토리"), ReturnedInventory))
	{
		ReturnedInventory->SetCatalogOverride(Context.Catalog);
		TestTrue(TEXT("미완료 저장 상태에서 귀환 런타임 복원"), Context.Server->RestoreRuntime(TEXT("OwnerA"), ReturnedInventory, Error));
		TestEqual(TEXT("최신 물품 상태로 복원"), ReturnedInventory->CountByItemId(PDProfileSyncTests::TAG_ProfileMaterial), 2);
	}
	TestFalse(TEXT("귀환 허용이 출격 저장 게이트를 해제하지 않음"), Context.Server->CaptureRuntime(TEXT("OwnerA"), Context.Inventory, Error));
	TestTrue(TEXT("재시도 성공 응답"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), Checkpoint.ResultId, true, 5, TEXT("")));
	TestTrue(TEXT("중복 성공 응답 허용"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), Checkpoint.ResultId, true, 5, TEXT("")));
	TestFalse(TEXT("늦은 실패가 성공을 취소하지 않음"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), Checkpoint.ResultId, false, 0, TEXT("")));
	TestTrue(TEXT("완료 후 다음 결과 생성"), Context.Server->CreateCheckpoint(TEXT("OwnerA"), Context.Inventory, Next, Error));
	TestEqual(TEXT("결과 순서 증가"), Next.Sequence, int64(2));
	TestFalse(TEXT("이전 결과의 성공이 새 결과를 완료시키지 않음"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), Checkpoint.ResultId, true, 5, TEXT("")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDLocalCheckpointIdempotencyTest, "PADO.Core.ProfileSync.LocalIdempotency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 중복 결과가 로컬 Revision을 반복 증가시키지 않으며 세션·프로필이 다른 결과를 거절합니다. */
bool FPDLocalCheckpointIdempotencyTest::RunTest(const FString& Parameters)
{
	PDProfileSyncTests::FContext Context;
	FString Error;
	TestTrue(TEXT("시험 프로필 캐시 생성"), Context.Local->CreateProfile(TEXT("SyncTest"), FGuid::NewGuid().ToString(EGuidFormats::Digits), Error));
	const FGuid SessionId = Context.Server->GetSessionId();
	TestTrue(TEXT("세션 바인딩"), Context.Local->BindSession(SessionId, Error));
	FPDProfileCheckpoint Checkpoint;
	Checkpoint.SessionId = SessionId;
	Checkpoint.ProfileId = Context.Local->GetProfile().ProfileId;
	Checkpoint.ResultId = FGuid::NewGuid();
	Checkpoint.Sequence = 1;
	Checkpoint.Items = Context.Inventory->MakeSnapshot();
	Checkpoint.NPCProgress.Money = 100;
	Checkpoint.NPCProgress.Revision = 3;
	Checkpoint.Clothing.Upper = TEXT("Beige");
	Checkpoint.Clothing.Mask = TEXT("Green");
	TestTrue(TEXT("확정 결과 반영"), Context.Local->CommitCheckpoint(Checkpoint, Context.Inventory, Error));
	TestTrue(TEXT("확정 의상을 로컬 프로필에 반영"), Context.Local->GetProfile().GetClothingSelection() == Checkpoint.Clothing);
	const int64 Revision = Context.Local->GetProfile().ProfileRevision;
	TestTrue(TEXT("중복 결과 수신"), Context.Local->CommitCheckpoint(Checkpoint, Context.Inventory, Error));
	TestEqual(TEXT("중복 결과는 Revision 유지"), Context.Local->GetProfile().ProfileRevision, Revision);
	FPDProfileCheckpoint InvalidProgress = Checkpoint;
	InvalidProgress.ResultId = FGuid::NewGuid();
	InvalidProgress.Sequence = 2;
	InvalidProgress.NPCProgress.Money = -1;
	TestFalse(TEXT("잘못된 개인 진행 결과는 전체 거절"), Context.Local->CommitCheckpoint(InvalidProgress, Context.Inventory, Error));
	TestEqual(TEXT("진행 검증 실패 시 물품 적용 개정도 유지"), Context.Local->GetProfile().ProfileRevision, Revision);
	TestEqual(TEXT("진행 검증 실패 시 기존 재화 유지"), Context.Local->GetProfile().NPCProgress.Money, int64(100));
	InvalidProgress.NPCProgress.Money = 50;
	InvalidProgress.NPCProgress.Revision = 2;
	TestFalse(TEXT("새 결과 순서로도 옛 NPC 개정을 되돌릴 수 없음"), Context.Local->CommitCheckpoint(InvalidProgress, Context.Inventory, Error));
	TestEqual(TEXT("옛 NPC 결과 거절 후 프로필 개정 유지"), Context.Local->GetProfile().ProfileRevision, Revision);
	Checkpoint.ResultId = FGuid::NewGuid();
	TestFalse(TEXT("같은 순서의 다른 결과 거절"), Context.Local->CommitCheckpoint(Checkpoint, Context.Inventory, Error));
	Checkpoint.Sequence = 2;
	Checkpoint.SessionId = FGuid::NewGuid();
	TestFalse(TEXT("다른 세션 결과 거절"), Context.Local->CommitCheckpoint(Checkpoint, Context.Inventory, Error));
	Checkpoint.SessionId = SessionId;
	Checkpoint.ProfileId = FGuid::NewGuid();
	TestFalse(TEXT("다른 프로필 결과 거절"), Context.Local->CommitCheckpoint(Checkpoint, Context.Inventory, Error));
	Context.Local->ReleaseSessionBinding();
	Checkpoint.ProfileId = Context.Local->GetProfile().ProfileId;
	TestFalse(TEXT("파기된 세션 결과 거절"), Context.Local->CommitCheckpoint(Checkpoint, Context.Inventory, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDExitCheckpointSupersessionTest, "PADO.Core.ProfileSync.ExitCheckpointSupersession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 정거장 종료는 미완료 결과가 있어도 최신 서버 상태를 확정하며 늦은 저장 응답으로 덮어쓰지 않습니다. */
bool FPDExitCheckpointSupersessionTest::RunTest(const FString& Parameters)
{
	PDProfileSyncTests::FContext Context;
	FString Error;
	FPDProfileData Profile;
	Profile.ProfileId = FGuid::NewGuid();
	Profile.ProfileRevision = 1;
	TestTrue(TEXT("서버 프로필 등록"), Context.Server->RegisterProfile(TEXT("OwnerA"), Profile, Context.Inventory, Error));
	FPDProfileCheckpoint Earlier;
	TestTrue(TEXT("이전 결과 생성"), Context.Server->CreateCheckpoint(TEXT("OwnerA"), Context.Inventory, Earlier, Error));
	TestEqual(TEXT("이전 저장 이후 아이템 변경"), Context.Inventory->ServerCreateItem(PDProfileSyncTests::TAG_ProfileMaterial, 2), EPDItemContainerResult::Success);
	FPDProfileCheckpoint Final;
	TestTrue(TEXT("미완료 저장 중 최종 종료 결과 생성"), Context.Server->CreateExitCheckpoint(TEXT("OwnerA"), Context.Inventory, Final, Error));
	TestEqual(TEXT("최종 결과 순서 증가"), Final.Sequence, Earlier.Sequence + 1);
	TestFalse(TEXT("이전 성공 응답이 최종 결과를 완료시키지 않음"), Context.Server->AcknowledgeCheckpoint(TEXT("OwnerA"), Earlier.ResultId, true, 2, TEXT("")));
	TestFalse(TEXT("최종 저장은 성공으로 미리 표시하지 않음"), Context.Server->FindProfile(TEXT("OwnerA"))->bCheckpointSaved);
	TestEqual(TEXT("최종 결과에 최신 물품 포함"), Final.Items.Inventory.Num(), 1);
	TestFalse(TEXT("종료 결과도 없는 참가자에게 생성 불가"), Context.Server->CreateExitCheckpoint(TEXT("Other"), Context.Inventory, Final, Error));
	return true;
}

#endif
