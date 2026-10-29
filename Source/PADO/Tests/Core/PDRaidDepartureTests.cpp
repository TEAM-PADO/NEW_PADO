#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDItemTestUtils.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Profile/PDProfileSubsystem.h"
#include "Core/GameFlow/PDGameFlowSubsystem.h"
#include "Character/PDPlayerController.h"
#include "Engine/GameInstance.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/PDWorldItemActor.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidDepartureTest, "PADO.Core.Raid.Departure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 이탈자의 결과·미완료 탈출 요청·관전 몸 정리와 실제 손 물품 제거를 검증합니다. */
bool FPDRaidDepartureTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("이탈 시험 월드"), World))
	{
		return false;
	}
	APDRaidGameMode* Mode = World->SpawnActor<APDRaidGameMode>();
	APDRaidGameState* State = World->SpawnActor<APDRaidGameState>();
	APDPlayerController* Guest = World->SpawnActor<APDPlayerController>();
	ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	APDPlayerController* Extracted = World->SpawnActor<APDPlayerController>();
	ATPSCharacterBase* ExtractedBody = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(500.0, 0.0, 0.0));
	if (!Mode || !State || !Guest || !Body || !Extracted || !ExtractedBody)
	{
		AddError(TEXT("이탈 시험 참가자 구성 실패"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	Mode->GameState = State;
	FPDProfileCheckpoint ExtractionCheckpoint;
	ExtractionCheckpoint.SessionId = FGuid::NewGuid();
	ExtractionCheckpoint.ResultId = FGuid::NewGuid();
	Extracted->ProfileSessionId = ExtractionCheckpoint.SessionId;
	Extracted->ClientSaveProfileCheckpoint_Implementation(ExtractionCheckpoint, true);
	TestTrue(TEXT("GameState 탈출 복제 전에 성공 저장 RPC가 도착해도 성공 판정 유지"), Extracted->HasConfirmedRaidExtraction());
	Guest->ProfileSessionId = FGuid::NewGuid();
	Guest->ClientSaveProfileCheckpoint_Implementation(ExtractionCheckpoint, true);
	TestFalse(TEXT("다른 세션 결과는 탈출 확정으로 사용하지 않음"), Guest->HasConfirmedRaidExtraction());
	Guest->PlayerState = Body->GetPlayerState();
	Extracted->PlayerState = ExtractedBody->GetPlayerState();
	UPDItemDefinition* PocketDefinition = PDItemTestUtils::MakeHeldItemDefinition(GetTransientPackage(), 12);
	TestTrue(TEXT("실패 참가자의 시험 카탈로그 준비"), PDCharacterTestUtils::GiveItemCatalog(Body, {PocketDefinition}));
	TestTrue(TEXT("탈출 참가자의 시험 카탈로그 준비"), PDCharacterTestUtils::GiveItemCatalog(ExtractedBody, {PocketDefinition}));
	FString SeedError;
	FPDPersonalItemSnapshot Seed;
	FPDItemContainerEntry& Carried = Seed.Inventory.AddDefaulted_GetRef();
	Carried.SlotIndex = 0;
	Carried.Item = FPDItemInstance::MakeNew(PocketDefinition->ItemId, 1);
	FPDItemContainerEntry& Protected = Seed.SafePocket.AddDefaulted_GetRef();
	Protected.SlotIndex = 0;
	Protected.Item = FPDItemInstance::MakeNew(PocketDefinition->ItemId, 1);
	Protected.Item.LoadedAmmo = 9;
	const FPDItemInstance ProtectedItem = Protected.Item;
	FPDPersonalItemSnapshot ExtractedSeed = Seed;
	ExtractedSeed.Inventory[0].Item.InstanceId = FGuid::NewGuid();
	ExtractedSeed.SafePocket[0].Item.InstanceId = FGuid::NewGuid();
	const FPDItemInstance ExtractedProtectedItem = ExtractedSeed.SafePocket[0].Item;
	UPDInventoryComponent* GuestInventory = Body->GetPlayerState<APDPlayerState>()->GetInventoryComponent();
	UPDInventoryComponent* ExtractedInventory = ExtractedBody->GetPlayerState<APDPlayerState>()->GetInventoryComponent();
	TestTrue(TEXT("이탈자 안전주머니 시험 사본"), GuestInventory->ServerApplySnapshot(Seed, SeedError));
	TestTrue(TEXT("탈출자 안전주머니 시험 사본"), ExtractedInventory->ServerApplySnapshot(ExtractedSeed, SeedError));
	/** 매치 시작의 맵 이동 부작용 없이 실제 진행 중 이탈 분기를 검사합니다. */
	FindFProperty<FNameProperty>(AGameMode::StaticClass(), TEXT("MatchState"))->SetPropertyValue_InContainer(Mode, MatchState::InProgress);
	State->InitializeRaidParticipants({Guest->PlayerState, Extracted->PlayerState});
	State->BeginExtraction(Guest->PlayerState, TEXT("Exit_A"), 5.0f, 20.0);
	Mode->PendingExtractionCompletions.Add(Guest->PlayerState, TEXT("Exit_A"));
	Mode->SpectatingBodies.Add(Guest->PlayerState, Body);
	Mode->NotifyControllerDisconnecting(Guest);
	TestEqual(TEXT("미탈출 연결 종료는 실패"), State->FindRaidParticipant(Guest->PlayerState)->State, EPDRaidParticipantState::Failed);
	TestTrue(TEXT("실제 이탈 상태 공개"), State->IsPlayerExiting(Guest->PlayerState));
	TestFalse(TEXT("늦은 체류 완료 요청 제거"), Mode->PendingExtractionCompletions.Contains(Guest->PlayerState));
	TestTrue(TEXT("관전으로 분리된 원래 몸도 제거"), Body->IsActorBeingDestroyed());
	TestTrue(TEXT("미탈출 연결 종료는 일반 휴대품 제거"), GuestInventory->GetEntries().IsEmpty());
	TestTrue(TEXT("몸 제거 후에도 안전주머니 개체·잔탄 보존"), GuestInventory->GetSafePocket().FindBySlot(0)
		&& *GuestInventory->GetSafePocket().FindBySlot(0) == ProtectedItem);
	TestFalse(TEXT("중복 연결 종료가 새 탈출을 만들지 않음"), State->CompleteExtraction(Guest->PlayerState));
	Mode->NotifyControllerDisconnecting(Guest);
	State->BeginExtraction(Extracted->PlayerState, TEXT("Exit_B"), 5.0f, 20.0);
	State->CompleteExtraction(Extracted->PlayerState);
	Mode->SpectatingBodies.Add(Extracted->PlayerState, ExtractedBody);
	Mode->NotifyControllerDisconnecting(Extracted);
	TestEqual(TEXT("이미 탈출한 사람의 성공 결과 유지"), State->FindRaidParticipant(Extracted->PlayerState)->State, EPDRaidParticipantState::Extracted);
	TestTrue(TEXT("탈출자의 실제 나가기도 별도로 표시"), State->IsPlayerExiting(Extracted->PlayerState));
	TestTrue(TEXT("탈출 확정 뒤 이탈은 일반 휴대품 보존"), !ExtractedInventory->GetEntries().IsEmpty());
	TestTrue(TEXT("탈출 확정 뒤 이탈도 안전주머니 보존"), ExtractedInventory->GetSafePocket().FindBySlot(0)
		&& *ExtractedInventory->GetSafePocket().FindBySlot(0) == ExtractedProtectedItem);
	State->RemoveRaidParticipant(Guest->PlayerState);
	TestNull(TEXT("Logout 뒤 파괴될 PlayerState를 명단에 남기지 않음"), State->FindRaidParticipant(Guest->PlayerState));
	TestEqual(TEXT("남은 참가자는 유지"), State->GetRaidParticipants().Num(), 1);
	State->BeginRaidClosing();
	TestTrue(TEXT("호스트 전체 종료 상태"), State->IsRaidClosing());
	TestTrue(TEXT("전체 종료는 남은 참가자의 이탈 상태"), State->IsPlayerExiting(Extracted->PlayerState));
	Mode->bHostClosing = true;
	Mode->ClosingHost = Extracted;
	Mode->ExitCheckpoints.Add(Extracted);
	Mode->ExitCheckpoints.Add(Guest);
	Mode->AdvanceRaidExits();
	TestTrue(TEXT("호스트보다 원격 참가자 복귀 통지를 먼저 발행"), Mode->ReturnIssued.Contains(Guest));
	TestFalse(TEXT("원격 연결이 남아 있으면 호스트 복귀 보류"), Mode->ReturnIssued.Contains(Extracted));
	Mode->ExitCheckpoints.Remove(Guest);
	Mode->AdvanceRaidExits();
	TestTrue(TEXT("원격 Logout 이후 저장 완료 없이 호스트 복귀 발행"), Mode->ReturnIssued.Contains(Extracted));
	Mode->AdvanceRaidExits();
	TestEqual(TEXT("진행 확인 반복으로 복귀 통지 중복 발행하지 않음"), Mode->ReturnIssued.Num(), 2);

	/** 실제 HeldItem EndPlay 경로 앞에서 파괴 API를 호출해 바닥으로 다시 나오는 회귀를 검증합니다. */
	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(1000.0, 0.0, 0.0));
	UPDItemDefinition* Definition = PDItemTestUtils::MakeHeldItemDefinition(GetTransientPackage(), 0);
	APDWorldItemActor* Item = PDItemTestUtils::SpawnHeldItem(*World, *Definition);
	APDWorldItemActor* GroundItem = PDItemTestUtils::SpawnHeldItem(*World, *Definition);
	if (TestNotNull(TEXT("손 물품 제거 시험 몸"), Holder) && TestNotNull(TEXT("손 물품"), Item)
		&& TestNotNull(TEXT("기존 바닥 물품"), GroundItem))
	{
		TestTrue(TEXT("손 소켓 준비"), PDCharacterTestUtils::ConfigureHolderSocket(Holder));
		TestTrue(TEXT("손 물품 들기"), Holder->GetHeldItemComponent()->TryPickUp(Item));
		Mode->DestroyDepartingPawn(Holder);
		TestTrue(TEXT("몸 제거 전에 손 물품 파괴"), Item->IsActorBeingDestroyed());
		TestFalse(TEXT("이미 바닥에 놓인 다른 물품은 건드리지 않음"), GroundItem->IsActorBeingDestroyed());
	}
	FString Error;
	TestFalse(TEXT("잘못된 서버 나가기 요청은 거절"), Mode->TryLeaveRaid(nullptr, Error));
	const UFunction* Rpc = APDPlayerController::StaticClass()->FindFunctionByName(TEXT("ServerLeaveRaid"));
	if (TestNotNull(TEXT("레이드 나가기 RPC 등록"), Rpc))
	{
		TestTrue(TEXT("소유자 서버 Reliable 요청"), Rpc->HasAllFunctionFlags(static_cast<EFunctionFlags>(FUNC_Net | FUNC_NetServer | FUNC_NetReliable)));
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidDisconnectProfileTest, "PADO.Core.Profile.RaidDisconnectLoss",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** 검증 객체 없이도 본인 확정 캐시의 휴대품만 제거하고 늦은 다른 세션 결과를 거절하는지 검증합니다. */
bool FPDRaidDisconnectProfileTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>());
	TStrongObjectPtr<UPDProfileSubsystem> Profile(NewObject<UPDProfileSubsystem>(Instance.Get()));
	FString Error;
	TestFalse(TEXT("프로필 없는 단절 손실 거절"), Profile->CommitDisconnectedRaidLoss(Error));
	TestTrue(TEXT("고유 시험 프로필 생성"), Profile->CreateProfile(TEXT("RaidDisconnectTest"), FGuid::NewGuid().ToString(EGuidFormats::Digits), Error));
	TestFalse(TEXT("세션 바인딩 없는 손실 거절"), Profile->CommitDisconnectedRaidLoss(Error));
	const FGuid SessionId = FGuid::NewGuid();
	TestTrue(TEXT("본인 세션 바인딩"), Profile->BindSession(SessionId, Error));
	FStructProperty* Property = FindFProperty<FStructProperty>(UPDProfileSubsystem::StaticClass(), TEXT("Profile"));
	if (!TestNotNull(TEXT("시험 캐시 속성"), Property))
	{
		return false;
	}
	/** 파일을 만들거나 실제 참가자의 저장을 변경하지 않고 시험 캐시를 구성합니다. */
	FPDProfileData& Cache = *Property->ContainerPtrToValuePtr<FPDProfileData>(Profile.Get());
	Cache.bHasItemSnapshot = true;
	Cache.Items.Inventory.SetNum(1);
	Cache.Items.Equipment.SetNum(1);
	Cache.Items.Quickslots.SetNum(4);
	Cache.Items.Stash.SetNum(1);
	Cache.Items.Stash[0].Item.InstanceId = FGuid::NewGuid();
	const FGuid StashId = Cache.Items.Stash[0].Item.InstanceId;
	FPDItemContainerEntry& CachedProtected = Cache.Items.SafePocket.AddDefaulted_GetRef();
	CachedProtected.SlotIndex = 0;
	CachedProtected.Item = FPDItemInstance::MakeNew(FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Pistol.Basic")), 7);
	const FPDItemInstance CachedProtectedItem = CachedProtected.Item;
	const int64 PreviousRevision = Cache.ProfileRevision;
	TestTrue(TEXT("본인 세션의 단절 손실 반영"), Profile->CommitDisconnectedRaidLoss(Error));
	const FPDProfileData Result = Profile->GetProfile();
	TestTrue(TEXT("인벤토리·장비·퀵슬롯 제거"), Result.Items.Inventory.IsEmpty() && Result.Items.Equipment.IsEmpty() && Result.Items.Quickslots.IsEmpty());
	TestEqual(TEXT("창고 소유 물품 유지"), Result.Items.Stash[0].Item.InstanceId, StashId);
	TestTrue(TEXT("단절은 검증된 로컬 캐시의 안전주머니 ID·수량 유지"), Result.Items.SafePocket.Num() == 1
		&& Result.Items.SafePocket[0].Item == CachedProtectedItem);
	TestEqual(TEXT("최신 저장 Revision 발급"), Result.ProfileRevision, PreviousRevision + 1);
	Profile->ReleaseSessionBinding();
	TestFalse(TEXT("종료한 세션의 중복 손실 거절"), Profile->CommitDisconnectedRaidLoss(Error));
	FPDProfileCheckpoint Late;
	Late.ProfileId = Result.ProfileId;
	Late.SessionId = SessionId;
	Late.ResultId = FGuid::NewGuid();
	Late.Sequence = 1;
	TestFalse(TEXT("늦은 서버 결과가 손실 캐시를 덮어쓰지 않음"), Profile->CommitCheckpoint(Late, nullptr, Error));
	Profile->Deinitialize();
	return true;
}

#endif
