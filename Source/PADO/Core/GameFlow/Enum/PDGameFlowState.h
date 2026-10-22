#pragma once

#include "CoreMinimal.h"
#include "PDGameFlowState.generated.h"

/**
 * 클라이언트 로컬의 상위 게임 흐름 상태입니다.
 * 서버 게임 규칙은 GameMode와 GameState가 계속 담당합니다.
 */
UENUM(BlueprintType)
enum class EPDGameFlowState : uint8
{
	/** @brief 폐기된 개인 거점의 예약 값입니다. 기존 에셋의 이름·숫자 보존용이며 발행하거나 재사용하지 않습니다. */
	PersonalBase = 0 UMETA(Hidden),
	SearchingSessions = 1 UMETA(DisplayName = "Searching Sessions"),
	CreatingSession = 2 UMETA(DisplayName = "Creating Session"),
	AwaitingPassword = 3 UMETA(DisplayName = "Awaiting Password"),
	JoiningSession = 4 UMETA(DisplayName = "Joining Session"),
	TravelingToStation = 5 UMETA(DisplayName = "Traveling To Station"),
	Station = 6 UMETA(DisplayName = "Station"),
	TravelingToRaid = 7 UMETA(DisplayName = "Traveling To Raid"),
	RaidLoading = 8 UMETA(DisplayName = "Raid Loading"),
	RaidActive = 9 UMETA(DisplayName = "Raid Active"),
	ReturningToStation = 10 UMETA(DisplayName = "Returning To Station"),
	ClosingSession = 11 UMETA(DisplayName = "Closing Session"),
	/** @brief 폐기된 거점 복귀의 예약 값입니다. 다른 상태에 12를 할당하지 않습니다. */
	ReturningToPersonalBase = 12 UMETA(Hidden),
	RecoveringJoin = 13 UMETA(DisplayName = "Recovering Join"),
	/** 로컬 메뉴에서 데이터 선택과 방 생성·참가를 기다립니다. */
	MainMenu = 14 UMETA(DisplayName = "Main Menu"),
	/** 기존 세션 정리 후 로컬 메뉴 맵을 여는 중입니다. */
	ReturningToMainMenu = 15 UMETA(DisplayName = "Returning To Main Menu"),
	/** 참가 대상만 보관하며 UI의 데이터 선택과 명시적인 계속 요청을 기다립니다. */
	AwaitingProfile = 16 UMETA(DisplayName = "Awaiting Profile")
};
