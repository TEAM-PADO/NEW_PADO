#pragma once

#include "CoreMinimal.h"
#include "PDSessionOperation.generated.h"

/** @brief 결과가 속한 작업입니다. 프로필 파일 저장의 작업·요청 번호와는 별개입니다. */
UENUM(BlueprintType)
enum class EPDSessionOperation : uint8
{
	/** 아직 작업 결과가 없습니다. */
	None,
	/** 방 생성이며 기존 방 정리와 캠프 이동도 같은 상위 요청에 속합니다. */
	Create,
	/** 게임 내 방 목록 검색입니다. 검색 결과 0개는 성공입니다. */
	Search,
	/** 선택한 방 참가와 서버 연결입니다. */
	Join,
	/** 비밀번호 입력 단계에서 즉시 거절된 제출입니다. */
	Password,
	/** 로컬 OSS 세션 파기입니다. 파일 저장 완료를 의미하지 않습니다. */
	Destroy,
	/** 참가 실패 뒤 남은 로컬 세션 정리입니다. */
	JoinCleanup,
	/** 정거장·레이드의 서버 승인 나가기 요청입니다. */
	Leave,
	/** 서버 승인 이후 개인 메인 메뉴 복귀입니다. */
	ReturnToMenu,
	/** 파티 전체 레이드 이동입니다. */
	TravelToRaid,
	/** 파티 전체 캠프 귀환입니다. */
	ReturnToStation,
	/** 플레이 중 서버 연결 단절입니다. 정상 승인 나가기는 제외합니다. */
	Connection
};
