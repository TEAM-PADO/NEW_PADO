#pragma once

#include "CoreMinimal.h"
#include "PDProfileResultCode.generated.h"

/** UI는 이 코드로 분기하고 Error 문자열은 진단에만 사용합니다. 파일 성공과 요청 접수를 구분합니다. */
UENUM(BlueprintType)
enum class EPDProfileResultCode : uint8
{
	/** 작업이 실제로 완료됐습니다. 생성 요청에서는 최초 파일 저장까지 성공한 상태입니다. */
	Success,
	/** 요청만 접수했습니다. 같은 RequestId의 완료 이벤트를 기다려야 합니다. */
	Pending,
	/** UI 슬롯 번호가 0~2 범위를 벗어났습니다. */
	InvalidSlot,
	/** 로컬 플레이어·온라인 계정 공급자를 아직 사용할 수 없습니다. */
	AccountUnavailable,
	/** Steam 계정이 로그인되어 있지 않습니다. 다른 로컬 계정으로 자동 대체하지 않습니다. */
	NotLoggedIn,
	/** 작업 중 계정이 변경됐거나 선택한 프로필의 소유자와 현재 계정이 다릅니다. */
	AccountChanged,
	/** 다른 파일 작업·결과 통지·자동 재시도가 진행 중입니다. */
	Busy,
	/** 세션에 바인딩된 동안 슬롯 교체·삭제·목록 작업을 할 수 없습니다. */
	SessionBound,
	/** 최신 변경이 아직 파일에 저장되지 않았습니다. 먼저 저장해야 합니다. */
	UnsavedChanges,
	/** 새 데이터 생성 대상에 파일이 이미 존재합니다. 자동 덮어쓰지 않습니다. */
	SlotOccupied,
	/** 해당 슬롯에 파일이 없습니다. 목록에서는 빈 슬롯을 의미합니다. */
	SlotNotFound,
	/** 파일을 읽거나 SaveGame으로 복원하지 못했습니다. 기존 파일은 유지합니다. */
	ReadFailed,
	/** 저장 파일 또는 아이템 스냅샷 버전을 지원하지 않습니다. */
	UnsupportedVersion,
	/** 파일 내부 소유 계정이 요청 계정과 다릅니다. */
	OwnerMismatch,
	/** 프로필 식별자·Revision 등 저장 메타데이터가 유효하지 않습니다. */
	InvalidProfile,
	/** 생성·로드할 계정 ID 또는 기존 개발 슬롯 ID 형식이 유효하지 않습니다. */
	InvalidIdentifier,
	/** 아직 선택한 개인 프로필이 없습니다. */
	NoProfile,
	/** 저장 요청 번호 또는 대기 큐 한도에 도달했습니다. */
	RequestLimit,
	/** 파일 저장에 실패했습니다. 최신 캐시는 유지합니다. */
	SaveFailed,
	/** 앞선 저장 실패로 이 대기 요청이 취소됐습니다. */
	Cancelled,
	/** 지정한 파일 삭제에 실패했습니다. 캐시는 삭제 성공 전까지 유지합니다. */
	DeleteFailed,
	/** 서브시스템이 종료 중이어서 새 작업을 받지 않습니다. */
	ShuttingDown
};
