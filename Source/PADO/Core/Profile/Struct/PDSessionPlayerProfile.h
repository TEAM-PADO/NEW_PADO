#pragma once

#include "CoreMinimal.h"
#include "Core/Profile/Struct/PDProfileCheckpoint.h"
#include "Core/Profile/Struct/PDSessionNPCReceipt.h"
#include "PDSessionPlayerProfile.generated.h"

class UPDInventoryComponent;
class UPDServiceComponent;

/** 서버만 보관하는 참가자별 런타임 사본과 마지막 저장 결과입니다. 다른 참가자에게 복제하지 않습니다. */
USTRUCT()
struct PADO_API FPDSessionPlayerProfile
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid ProfileId;
	UPROPERTY()
	FPDPersonalItemSnapshot RuntimeItems;
	/** NPC 확정 이벤트와 맵 이동·출격·결과 저장에서 함께 유지하는 개인 진행입니다. */
	UPROPERTY()
	FPDServiceProgressData RuntimeNPCProgress;
	UPROPERTY()
	FName LastSelectedAbility;
	UPROPERTY()
	FPDClothingSelection Clothing;
	UPROPERTY()
	FPDProfileCheckpoint Checkpoint;
	UPROPERTY()
	int64 LastSavedClientRevision = 0;
	UPROPERTY()
	bool bCheckpointSaved = false;
	UPROPERTY()
	FString LastSaveError;

	UPROPERTY()
	FGuid ActiveRaidId;
	UPROPERTY()
	FGuid ResolvedRaidId;
	/** 이번 레이드의 획득·손실 표시를 시작 상태와 비교하기 위한 서버 전용 사본입니다. 영구 저장하지 않습니다. */
	UPROPERTY()
	FGuid RaidStartSnapshotId;
	UPROPERTY()
	FPDPersonalItemSnapshot RaidStartItems;
	UPROPERTY()
	bool bHasRaidStartSnapshot = false;
	/** 출격 기록의 저장 도중 서버 인벤토리가 바뀌면 최신 상태를 다시 기록하기 위한 버전입니다. */
	UPROPERTY()
	int32 CheckpointInventoryRevision = INDEX_NONE;
	/** NPC 접수와 실제 저장 체크포인트가 공유하는 결과 순서입니다. NPC 개정 번호와는 별개입니다. */
	UPROPERTY()
	int64 LastResultSequence = 0;
	UPROPERTY()
	FPDServicePersistenceContext NPCContext;
	UPROPERTY()
	TArray<FPDSessionNPCReceipt> NPCReceipts;
	/** 오래된 중복 기록이 용량 한도로 제거돼도 같은 요청을 새 결과로 채택하지 않습니다. */
	UPROPERTY()
	int64 LastNPCRequestId = 0;
	/** 같은 인벤토리의 반복 초기화가 플레이 중 변경을 덮어쓰지 않도록 구분합니다. */
	TWeakObjectPtr<UPDInventoryComponent> LastRestoredNPCInventory;
	/** 같은 Controller·PlayerState가 유지되는 이동도 새 복원 세대로 구분합니다. */
	TWeakObjectPtr<UWorld> LastNPCRestoreWorld;
	/** 확정 통지 전의 동기 콜백이 새 물품과 옛 진행을 섞어 저장하지 않도록 현재 서버 끝점을 대조합니다. */
	TWeakObjectPtr<UPDServiceComponent> NPCServiceEndpoint;

	/** 실패나 무응답도 미완료로 남깁니다. 새 결과와 이동은 완료 또는 명시적 정책까지 대기합니다. */
	bool HasUnfinishedCheckpoint() const { return Checkpoint.ResultId.IsValid() && !bCheckpointSaved; }
};
