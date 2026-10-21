#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Struct/PDServiceSaveNotification.h"
#include "PDProfileNPCSaveTrack.generated.h"

/** 맵·Controller 수명과 독립적인 로컬 NPC 결과 추적입니다. 저장 파일에는 넣지 않습니다. */
USTRUCT()
struct FPDProfileNPCSaveTrack
{
	GENERATED_BODY()

	UPROPERTY()
	FPDServiceSaveNotification Latest;
	/** 이 결과를 처음 포함한 승인된 체크포인트의 로컬 개정입니다. 0이면 아직 파일 저장 대상이 아닙니다. */
	UPROPERTY()
	int64 IncludedProfileRevision = 0;
};
