#pragma once

#include "CoreMinimal.h"

class AActor;
class UWorld;

/**
 * @brief 생성한 상자가 평평한 바닥에 놓였는지 바닥 다섯 점(네 모서리 안쪽 3cm + 가운데)으로 검사합니다.
 * 바닥 박스 스윕은 첫 접촉(잔해 꼭대기)에 상자를 얹으므로, 생성 뒤 실제 액터 크기로 다시 확인하고 필요하면 수평으로 비켜 평평한 자리를 찾습니다.
 */
namespace PDLootFloor
{
	/** @brief 한 점 아래로 쏜 바닥 트레이스 결과입니다. */
	struct FProbe
	{
		bool bHit = false;
		double Z = 0.0;
		double NormalZ = 1.0;
		/** @brief 맞은 메시가 잔해·돌무더기 같은 소품입니다(메시 이름으로 판정). */
		bool bDebris = false;
		/** @brief 맞은 것이 랜드스케이프(자연 지형)입니다. 완만한 굴곡은 허용합니다. */
		bool bLandscape = false;
	};

	enum class EResult : uint8
	{
		/** @brief 다섯 점 모두 바닥이 고르고 상자 바닥과 붙어 있습니다. */
		Flat,
		/** @brief 범위 안에 바닥이 전혀 없어 판단하지 않습니다(그대로 둠). */
		NoFloor,
		/** @brief 일부 점 아래가 비었거나 상자 바닥과 크게 떨어졌습니다. */
		Floating,
		/** @brief 점 사이 높이차가 허용치를 넘거나 모서리가 바닥에 묻혔습니다. */
		Uneven,
		/** @brief 바닥이 기울었습니다. */
		Steep,
		/** @brief 잔해·돌무더기 소품 위입니다. */
		Debris,
	};

	/** @brief 점 사이 높이차와 상자 바닥과의 틈 허용치(cm)입니다. */
	constexpr double MaxStepCm = 5.0;
	/** @brief 바닥으로 인정하는 최소 법선 Z(약 18도)입니다. */
	constexpr double MinNormalZ = 0.95;
	/** @brief 다섯 점이 모두 랜드스케이프일 때의 높이차 허용치와 최소 법선 Z(약 25도)입니다. 야외 지형의 자연스러운 굴곡은 잔해가 아니므로 넉넉히 봅니다. */
	constexpr double MaxStepLandscapeCm = 10.0;
	constexpr double MinNormalZLandscape = 0.9;
	/** @brief 평평한 자리를 찾아 수평으로 비켜 보는 최대 거리(cm)입니다. */
	constexpr double MaxRelocateCm = 60.0;

	/** @brief 다섯 점 결과와 상자 바닥 높이로 판정합니다(월드 없이 시험 가능). */
	PADO_API EResult EvaluateProbes(TConstArrayView<FProbe> Probes, double BottomZ);

	/** @brief 판정이 상자를 그대로 둬도 되는 결과인지 봅니다. */
	inline bool IsAcceptable(const EResult Result) { return Result == EResult::Flat || Result == EResult::NoFloor; }

	/** @brief 로그용 짧은 이름입니다. */
	PADO_API const TCHAR* ToString(EResult Result);

	/** @brief 메시 이름이 잔해·돌무더기 소품인지 봅니다. */
	PADO_API bool IsDebrisMeshName(const FString& MeshName);

	/** @brief 실제 액터(스태틱 메시 컴포넌트 합친 크기)의 현재 자리 바닥을 검사합니다. */
	PADO_API EResult CheckActorFloor(const UWorld* World, const AActor& Box);

	/**
	 * @brief 현재 자리부터 최대 MaxRelocateCm까지 수평으로 비켜 보며 평평하고 겹치지 않는 자리를 찾아 옮깁니다.
	 * 높이는 그 자리 바닥에 맞춥니다. 찾으면 true, 끝까지 없으면 false(상자는 원래 자리에 그대로)입니다.
	 */
	PADO_API bool MoveToFlatSpot(UWorld* World, AActor& Box, double& OutMovedCm);
}
