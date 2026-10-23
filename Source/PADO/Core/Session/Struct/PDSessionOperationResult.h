#pragma once

#include "CoreMinimal.h"
#include "Core/Session/Enum/PDSessionOperation.h"
#include "Core/Session/Enum/PDSessionResultCode.h"
#include "Core/Session/Struct/PDSessionEntry.h"
#include "PDSessionOperationResult.generated.h"

/** @brief 세션 코드형 결과의 값 사본입니다. 상태 원본이나 서버 입장 승인은 아닙니다. */
USTRUCT(BlueprintType)
struct PADO_API FPDSessionOperationResult
{
	GENERATED_BODY()

	/** 같은 서브시스템의 요청 식별자입니다. 프로필 RequestId나 UI 자체 요청 번호와 비교하지 않습니다. */
	UPROPERTY(BlueprintReadOnly)
	FGuid RequestId;
	/** 결과를 만든 작업입니다. */
	UPROPERTY(BlueprintReadOnly)
	EPDSessionOperation Operation = EPDSessionOperation::None;
	/** UI 표시·분기와 복구 판단의 기준입니다. */
	UPROPERTY(BlueprintReadOnly)
	EPDSessionResultCode Code = EPDSessionResultCode::None;
	/** 정리 실패 때 보존한 최초 참가 거절 코드입니다. 그 외에는 None입니다. */
	UPROPERTY(BlueprintReadOnly)
	EPDSessionResultCode OriginalCode = EPDSessionResultCode::None;
	/** @brief PasswordCooldown 발행 시점의 남은 초입니다. -1은 시간 불명, 0은 수신한 제한의 만료입니다. */
	UPROPERTY(BlueprintReadOnly)
	double PasswordRetryRemainingSeconds = -1.0;
	/** 로그용 설명입니다. 새 API는 PDPassword URL 값은 가려서 전달합니다. */
	UPROPERTY(BlueprintReadOnly)
	FString Error;
	/** OSS 참가 성공 때만 설정됩니다. 비밀번호를 붙이지 않은 연결 주소입니다. */
	UPROPERTY(BlueprintReadOnly)
	FString ConnectString;
	/** OSS 검색 성공 결과입니다. 빈 목록도 성공입니다. */
	UPROPERTY(BlueprintReadOnly)
	TArray<FPDSessionEntry> Sessions;
};
