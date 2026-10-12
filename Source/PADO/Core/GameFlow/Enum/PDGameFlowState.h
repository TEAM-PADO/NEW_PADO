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
	PersonalBase UMETA(DisplayName = "Personal Base"),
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
	ReturningToPersonalBase UMETA(DisplayName = "Returning To Personal Base"),
	RecoveringJoin UMETA(DisplayName = "Recovering Join")
};
