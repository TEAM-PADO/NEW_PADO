#pragma once

#include "CoreMinimal.h"
#include "Inventory/Struct/PDPersonalItemSnapshot.h"
#include "PDProfileCheckpoint.generated.h"

/** 서버가 확정한 개인 저장 결과입니다. 로컬 파일 요청 ID와 별개의 결과 ID를 사용합니다. */
USTRUCT()
struct PADO_API FPDProfileCheckpoint
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid SessionId;
	UPROPERTY()
	FGuid ProfileId;
	UPROPERTY()
	FGuid ResultId;
	UPROPERTY()
	int64 Sequence = 0;
	UPROPERTY()
	FPDPersonalItemSnapshot Items;
};
