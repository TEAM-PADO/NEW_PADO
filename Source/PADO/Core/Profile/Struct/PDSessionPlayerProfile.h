#pragma once

#include "CoreMinimal.h"
#include "Core/Profile/Struct/PDProfileCheckpoint.h"
#include "PDSessionPlayerProfile.generated.h"

/** 서버만 보관하는 참가자별 런타임 사본과 마지막 저장 결과입니다. 다른 참가자에게 복제하지 않습니다. */
USTRUCT()
struct PADO_API FPDSessionPlayerProfile
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid ProfileId;
	UPROPERTY()
	FPDPersonalItemSnapshot RuntimeItems;
	/** 맵 이동·출격·결과 저장에서도 유지하는 개인 진행입니다. NPC 이벤트 연결은 별도 단계입니다. */
	UPROPERTY()
	FPDServiceProgressData RuntimeNPCProgress;
	UPROPERTY()
	FName LastSelectedAbility;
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
	/** 출격 기록의 저장 도중 서버 인벤토리가 바뀌면 최신 상태를 다시 기록하기 위한 버전입니다. */
	UPROPERTY()
	int32 CheckpointInventoryRevision = INDEX_NONE;

	/** 실패나 무응답도 미완료로 남깁니다. 새 결과와 이동은 완료 또는 명시적 정책까지 대기합니다. */
	bool HasUnfinishedCheckpoint() const { return Checkpoint.ResultId.IsValid() && !bCheckpointSaved; }
};
