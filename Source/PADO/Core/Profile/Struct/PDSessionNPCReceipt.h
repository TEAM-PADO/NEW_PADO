#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Struct/PDServiceCheckpointReceipt.h"
#include "NPC/Service/Struct/PDServiceSaveNotification.h"
#include "PDSessionNPCReceipt.generated.h"

/** 서버가 접수한 NPC 결과입니다. 파일 저장 요청과 독립적이며 맵 이동 동안 중복 접수를 구분합니다. */
USTRUCT()
struct PADO_API FPDSessionNPCReceipt
{
	GENERATED_BODY()

	UPROPERTY()
	FPDServiceCheckpointReceipt Receipt;
	/** 일반 체크포인트와 같은 서버 결과 순번을 사용하지만 저장 대기 상태는 만들지 않습니다. */
	UPROPERTY()
	int64 Sequence = 0;
	/** 같은 요청 ID의 다른 값 재전달을 검출하기 위한 프로세스 내부 비교값입니다. 보안 인증값이 아닙니다. */
	UPROPERTY()
	FString Fingerprint;
	/** 소유자 파일 시도의 최신 상태를 서버에 보관하고 현재 NPC 끝점에 재전달합니다. */
	UPROPERTY()
	FPDServiceSaveNotification FileSave;
};
