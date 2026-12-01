// 포함 기능
// - 사격 소음 메시지에는 총구 위치만 있으므로, 쏜 사람의 지금 시점과 총기 규칙으로 탄이 날아간 선을 다시 만든다
// - 그 선이 어떤 위치를 스쳤는지(근접 탄) 판정한다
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

	/** 탄착점이나 탄이 날아간 선에서 Range(+거리에 따른 퍼짐 증가) 안이면 참이다. */
	PADO_API bool IsNearShot(const FVector& Location, const FVector& ShotStart, const FVector& Impact, float Range, float SpreadTan);
}
