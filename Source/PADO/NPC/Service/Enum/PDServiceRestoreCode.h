// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDServiceRestoreCode.generated.h"

/** NPC 진행 복원 단계(Begin·Prepare·Apply·Complete)의 결과입니다. 진단 문구는 `FPDServiceRestoreResult::Error`입니다. */
UENUM(BlueprintType)
enum class EPDServiceRestoreCode : uint8
{
	/** 이 단계를 마쳤습니다. */
	Success,
	/** 지금 값과 같아 바꾸지 않았습니다. 성공으로 취급합니다. */
	NoChange,
	/** 서버가 아닙니다. */
	NotAuthority,
	/** 문맥이 비었거나 지금 묶인 세션·프로필과 다릅니다. */
	InvalidContext,
	/** 지난 복원 세대의 호출입니다. 무시합니다. */
	StaleContext,
	/** 지금 해석할 수 없는 상위 저장 버전입니다. 원본은 코어가 보존합니다. */
	UnsupportedVersion,
	/** 음수·중복·모순 등 손상된 값입니다. */
	InvalidData,
	/** 지금 데이터에 없는 의뢰·연구·서비스·지역 ID입니다. 처리 범위가 정해질 때까지 원본을 보존하고 서비스를 막습니다. */
	UnknownDefinition,
	/** 서비스가 이미 진행된 뒤의 옛 개정이거나, 같은 개정의 다른 값입니다. */
	RevisionConflict,
	/** 서비스 요청을 처리하는 중입니다. 끝난 뒤 다시 부릅니다. */
	Busy,
	/** 앞 단계가 끝나지 않았거나 토큰이 맞지 않습니다. Complete는 코어가 확정 통지를 구독한 뒤에만 됩니다. */
	NotPrepared
};
