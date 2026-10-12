#pragma once

#include "CoreMinimal.h"
#include "PDProfileSaveResult.generated.h"

/** 저장 완료를 해당 요청 및 확정된 데이터 버전과 연결하는 결과입니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDProfileSaveResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	int64 RequestId = 0;

	UPROPERTY(BlueprintReadOnly)
	int64 ProfileRevision = 0;

	UPROPERTY(BlueprintReadOnly)
	FString SlotName;

	UPROPERTY(BlueprintReadOnly)
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly)
	FString Error;
};
