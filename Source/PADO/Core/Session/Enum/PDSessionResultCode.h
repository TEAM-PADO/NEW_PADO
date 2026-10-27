#pragma once

#include "CoreMinimal.h"
#include "PDSessionResultCode.generated.h"

/** @brief UI는 코드로 분기하고 Error는 진단에 사용합니다. 기존 게임 규칙은 바꾸지 않습니다. */
UENUM(BlueprintType)
enum class EPDSessionResultCode : uint8
{
	/** 아직 결과가 없습니다. */
	None,
	/** 해당 OSS 작업이 완료됐습니다. OSS 참가 성공은 캠프 프로필 복원 성공과 다릅니다. */
	Success,
	/** 외부 공급자·엔진이 구체적인 원인을 제공하지 않은 실패입니다. */
	UnknownFailure,
	/** 진행 중 요청은 유지한 채 새 요청만 거절했습니다. */
	OperationInProgress,
	/** OSS 또는 필요한 코어 서브시스템이 없습니다. */
	ServiceUnavailable,
	/** 로컬 플레이어 또는 소유 Controller가 없습니다. */
	LocalPlayerUnavailable,
	/** 현재 메뉴·세션 단계에서 허용되지 않는 요청입니다. */
	InvalidState,
	/** 제품 ID 등 입력값이 유효하지 않습니다. */
	InvalidArgument,
	/** 선택 프로필의 로드·저장·세션 사용 준비가 끝나지 않았습니다. */
	ProfileNotReady,
	/** 검색 결과가 무효이거나 해당 방이 없어졌습니다. */
	SessionUnavailable,
	/** 서버 또는 OSS에서 정원 초과를 확인했습니다. */
	SessionFull,
	/** 출격 승인 등으로 서버가 신규 참가를 마감했습니다. */
	JoinClosed,
	/** 기존 비밀번호 형식에 맞지 않습니다. 서버 비밀번호 오답과 구분합니다. */
	PasswordFormatInvalid,
	/** 서버가 비밀번호 불일치를 확인했습니다. */
	PasswordIncorrect,
	/** 서버의 실패 횟수 제한으로 재시도 대기 중입니다. 남은 초는 이 코드로 알 수 없습니다. */
	PasswordCooldown,
	/** 서버 입장 검증에 사용할 Steam 식별자가 없습니다. */
	IdentityRequired,
	/** OSS 방 생성 실패입니다. */
	CreateFailed,
	/** OSS 검색 실패입니다. 빈 검색 결과와 구분합니다. */
	SearchFailed,
	/** 더 구체적인 원인을 알 수 없는 OSS 참가 실패입니다. */
	JoinFailed,
	/** OSS가 이미 참가한 세션이라고 거절했습니다. */
	AlreadyInSession,
	/** 참가 주소를 얻을 수 없습니다. */
	AddressUnavailable,
	/** 로컬 OSS 세션 파기 실패입니다. */
	DestroyFailed,
	/** 메뉴·캠프·레이드 목적지 설정이 유효하지 않습니다. */
	InvalidMapConfiguration,
	/** 엔진이 맵 이동을 거절하거나 실패했습니다. */
	TravelFailed,
	/** 연결 제한 시간을 초과했습니다. */
	ConnectionTimeout,
	/** 플레이 중 서버 연결이 종료됐습니다. */
	ConnectionLost,
	/** 구체적인 원인을 알 수 없는 네트워크 실패입니다. */
	NetworkFailed,
	/** 참가 실패 뒤 로컬 세션 정리에 실패했습니다. OriginalCode로 최초 원인을 제공합니다. */
	JoinCleanupFailed,
	/** 호스트 권한이 없는 맵 이동 요청입니다. */
	NotHost,
	/** 출격 전에 필수 자원 준비가 실패했습니다. 기존 숫자 값을 유지하기 위해 끝에 추가합니다. */
	RegionAssetLoadFailed,
	/** 서버가 정한 필수 자원 준비·응답 제한 시간을 초과했습니다. */
	RegionAssetLoadTimeout
};
