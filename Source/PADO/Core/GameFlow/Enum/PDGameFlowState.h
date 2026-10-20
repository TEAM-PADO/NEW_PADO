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
	/** 기존 UI의 컴파일·직렬화 호환용이며 코어에서 발행하지 않습니다. */
	PersonalBase UMETA(Hidden),
	SearchingSessions UMETA(DisplayName = "Searching Sessions"),
	CreatingSession UMETA(DisplayName = "Creating Session"),
	AwaitingPassword UMETA(DisplayName = "Awaiting Password"),
	JoiningSession UMETA(DisplayName = "Joining Session"),
	TravelingToStation UMETA(DisplayName = "Traveling To Station"),
	Station UMETA(DisplayName = "Station"),
	TravelingToRaid UMETA(DisplayName = "Traveling To Raid"),
	RaidLoading UMETA(DisplayName = "Raid Loading"),
	RaidActive UMETA(DisplayName = "Raid Active"),
	ReturningToStation UMETA(DisplayName = "Returning To Station"),
	ClosingSession UMETA(DisplayName = "Closing Session"),
	ReturningToPersonalBase UMETA(Hidden),
	RecoveringJoin UMETA(DisplayName = "Recovering Join"),
	/** 로컬 메뉴에서 데이터 선택과 방 생성·참가를 기다립니다. */
	MainMenu UMETA(DisplayName = "Main Menu"),
	/** 기존 세션 정리 후 로컬 메뉴 맵을 여는 중입니다. */
	ReturningToMainMenu UMETA(DisplayName = "Returning To Main Menu"),
	/** 참가 대상만 보관하며 UI의 데이터 선택과 명시적인 계속 요청을 기다립니다. */
	AwaitingProfile UMETA(DisplayName = "Awaiting Profile")
};
