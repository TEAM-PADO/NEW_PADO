#pragma once

#include "CoreMinimal.h"

class AActor;

/** 캠프가 바꾸는 규칙이다. 캠프 여부는 정거장(IsPlayerInCamp)이 정하고, 여기서는 그 결과로 무엇이 달라지는지만 정한다. */
namespace PDCampRules
{
	/** Pawn 또는 PlayerState가 지금 캠프에 있는가. 정거장 밖이거나 참가자가 아니면 아니다. */
	PADO_API bool IsInCamp(const AActor* Participant);

	/** 사용 비용(탄약·물품)을 치르지 않는가. 확인(가진 물품, 빈 탄창)은 그대로 한다. */
	PADO_API bool WaivesConsumption(const AActor* User);

	/** 피해를 받아도 내려가지 않는 체력이다. 지금 체력보다 높여 주지는 않는다. */
	PADO_API float GetMinimumHealth(const AActor* Owner, float CurrentHealth);
}
