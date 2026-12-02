// 포함 기능
// - 사격 소음 메시지에는 총구 위치만 있으므로, 쏜 사람의 지금 시점과 총기 규칙으로 탄이 날아간 선을 다시 만든다
// - 그 선이 어떤 위치를 스쳤는지(근접 탄) 판정한다
// - 지금 쏘면 총알이 겨눈 부위까지 막히지 않고 닿는지(총구 앞 엄폐물 포함) 판정한다
#pragma once

#include "CoreMinimal.h"

class APawn;

namespace PDAIShotReconstruction
{
	/**
	 * 쏜 사람의 지금 시점에서 총기 규칙(UPDAimLineTraceTargeting)대로 한 발을 다시 만든다.
	 * 총구 소켓에서 쏘는 총이면 총구에서 다시 추적해 총구 바로 앞의 벽에서 멈춘다.
	 * OutSpreadTan은 지금 조준 상태의 퍼짐 반각 탄젠트다(산탄·지향사격·이동 중 퍼짐).
	 */
	PADO_API void RebuildShot(APawn& Shooter, FVector& OutStart, FVector& OutImpact, float& OutSpreadTan);

	/**
	 * Shooter가 지금 든 총으로 AimPoint를 쏘면 총알이 Target에 닿는가. 총알이 실제로 나가는 곳(총구, 없으면 시점)에서
	 * AimPoint까지 총알 채널로 본다. 처음 막힌 것이 Target(또는 Target이 가진 것)이거나 막히지 않으면 참이다. 조준 흔들림은 넣지 않는다.
	 */
	PADO_API bool CanShotReach(APawn& Shooter, const AActor& Target, const FVector& AimPoint);
	/** Start에서 AimPoint까지 총알 채널로 본다. 처음 막힌 것이 Target이거나 막히지 않으면 참이다. */
	PADO_API bool IsShotPathClear(APawn& Shooter, const AActor& Target, const FVector& Start, const FVector& AimPoint);

	/** 탄착점이나 탄이 날아간 선에서 Range(+거리에 따른 퍼짐 증가) 안이면 참이다. */
	PADO_API bool IsNearShot(const FVector& Location, const FVector& ShotStart, const FVector& Impact, float Range, float SpreadTan);
}
