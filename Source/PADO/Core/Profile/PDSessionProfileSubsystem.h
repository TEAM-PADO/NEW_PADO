#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/Profile/Struct/PDProfileData.h"
#include "Core/Profile/Struct/PDSessionPlayerProfile.h"
#include "PDSessionProfileSubsystem.generated.h"

class UPDInventoryComponent;
class UPDServiceComponent;
struct FPDServiceCommittedSnapshot;
struct FPDRaidResultPresentation;
enum class EPDRaidResultEndReason : uint8;

/** 맵 이동을 넘어 서버 참가자별 아이템 상태와 저장 확인 결과를 유지합니다. */
UCLASS()
class PADO_API UPDSessionProfileSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	/** 새 세션 또는 파기에서만 초기화합니다. 맵 이동에서는 호출하지 않습니다. */
	void ResetSession();
	/** 정상 이탈이 끝난 참가자의 캐시만 제거하여 같은 계정 재참가 시 새 프로필을 제출하게 합니다. */
	void RemoveParticipant(const FString& ParticipantId) { Profiles.Remove(ParticipantId); }
	/** 직렬화할 아이템 항목 수의 프로토타입 한도를 서버와 클라이언트가 공유합니다. */
	static bool IsWithinTransportLimits(const FPDPersonalItemSnapshot& Snapshot);
	FGuid GetSessionId() const { return SessionId; }
	const FPDSessionPlayerProfile* FindProfile(const FString& ParticipantId) const { return Profiles.Find(ParticipantId); }
	/** 최초 제출만 서버 인벤토리에 적용합니다. 중복 제출은 기존 런타임 상태를 덮어쓰지 않습니다. */
	bool RegisterProfile(const FString& ParticipantId, const FPDProfileData& Submitted, UPDInventoryComponent* Inventory, FString& OutError);
	/** 기존 등록·물품 복원과 NPC 복원 4단계를 조율합니다. Submitted가 null이면 현재 서버 캐시를 복원합니다. */
	bool InitializeNPCProfile(const FString& ParticipantId, const FPDProfileData* Submitted,
		UPDInventoryComponent* Inventory, UPDServiceComponent* Services, FString& OutError);
	/** 서버 내부 NPC 확정 사본만 접수합니다. 물품·진행을 함께 반영하며 파일 저장은 예약하지 않습니다. */
	bool AcceptNPCCommittedSnapshot(const FString& ParticipantId, const FPDServiceCommittedSnapshot& Snapshot,
		const UPDInventoryComponent* Inventory, FPDServiceCheckpointReceipt& OutReceipt, FString& OutError);
	/** Pulls server objective progress from the restored endpoint; never fabricates an NPC request/receipt. */
	bool CaptureQuestProgress(const FString& ParticipantId, const UPDServiceComponent& Services, FString& OutError);
	/** 해당 소유자의 알려진 접수에만 파일 상태를 반영하고 현재 NPC API에 전달합니다. */
	bool ApplyNPCFileSaveState(const FString& ParticipantId, const FPDServiceSaveNotification& Notification);
	/** 완료된 현재 NPC 문맥에 접수·파일 상태를 재전달합니다. 프로필이나 거래를 다시 적용하지 않습니다. */
	void ReplayNPCFileSaveStates(const FString& ParticipantId);
	/** 여행 직전 서버의 실제 값을 읽습니다. 이 캐시 갱신은 영구 저장을 확정하지 않습니다. */
	bool CaptureRuntime(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FString& OutError);
	/** 레이드 귀환에서만 미완료 저장과 독립적으로 최신 서버 상태를 보관합니다. 저장 성공 표시는 바꾸지 않습니다. */
	bool CaptureRuntimeForRaidReturn(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FString& OutError);
	bool RestoreRuntime(const FString& ParticipantId, UPDInventoryComponent* Inventory, FString& OutError) const;
	/** 서버 규칙에서만 호출합니다. 미완료 결과가 있으면 새 결과 대신 기존 결과를 재시도해야 합니다. */
	bool CreateCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FPDProfileCheckpoint& OutCheckpoint, FString& OutError);
	bool CreateClothingCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory, const FPDClothingSelection& Selection,
		FPDProfileCheckpoint& OutCheckpoint, FString& OutError);
	/** 승인된 정거장·레이드 이탈 시 이전 미완료 결과를 최신 상태로 대체합니다. 저장 성공으로 간주하지 않습니다. */
	bool CreateExitCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FPDProfileCheckpoint& OutCheckpoint, FString& OutError);
	/** 로딩 완료 뒤 출격 기록과 서버 물품을 같은 체크포인트로 생성합니다. 실제 파일 완료 ACK를 시작 조건으로 사용합니다. */
	bool CreateRaidStartCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
		const FGuid& RaidId, FPDProfileCheckpoint& OutCheckpoint, FString& OutError);
	/** 탈출·실패·시작 전 취소의 물품과 출격 기록 해제를 함께 생성하며 이전 미완료 결과를 대체합니다. */
	bool CreateRaidResultCheckpoint(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
		const FGuid& RaidId, FPDProfileCheckpoint& OutCheckpoint, FString& OutError);
	/** 시작·종료 스냅샷을 비교해 UI가 읽을 결과 자료만 만듭니다. 저장·지급·손실 처리는 하지 않습니다. */
	bool BuildRaidResultPresentation(const FString& ParticipantId, const FGuid& RaidId, FName RegionId,
		bool bExtracted, bool bPartyResolved, EPDRaidResultEndReason EndReason, double RaidStartedServerTime, double ResultServerTime,
		const FPDPersonalItemSnapshot& BeforeResolutionItems, const FPDPersonalItemSnapshot& FinalItems,
		FPDRaidResultPresentation& OutResult, FString& OutError) const;
	/** 같은 출격 기록의 실제 저장 성공과 현재 인벤토리 버전이 모두 일치해야 시작할 수 있습니다. */
	bool IsRaidStartSaved(const FString& ParticipantId, const UPDInventoryComponent* Inventory, const FGuid& RaidId) const;
	/** RPC 소유자로 구한 참가자와 현재 결과 ID를 대조합니다. 실패 시 완료로 처리하지 않습니다. */
	bool AcknowledgeCheckpoint(const FString& ParticipantId, const FGuid& ResultId, bool bSuccess, int64 ClientRevision, const FString& Error);

private:
	/** 복원 알림에서 같은 참가자의 초기화를 재진입하지 않도록 차단합니다. */
	TSet<FString> InitializingNPCParticipants;
	/** 기존 검증·스냅샷 경로를 재사용하며 종료 정책에서만 미완료 저장을 허용합니다. */
	bool CaptureRuntimeInternal(const FString& ParticipantId, const UPDInventoryComponent* Inventory, FString& OutError, bool bAllowUnfinished);
	/** 일반 체크포인트와 종료 체크포인트의 검증·순서 발급을 공유합니다. */
	bool CreateCheckpointInternal(const FString& ParticipantId, const UPDInventoryComponent* Inventory,
		FPDProfileCheckpoint& OutCheckpoint, FString& OutError, bool bAllowUnfinished,
		FGuid BeginRaidId = FGuid(), FGuid ResolveRaidId = FGuid());
	UPROPERTY(Transient)
	TMap<FString, FPDSessionPlayerProfile> Profiles;
	FGuid SessionId;
};
