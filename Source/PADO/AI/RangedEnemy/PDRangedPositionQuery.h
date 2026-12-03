// 포함 기능
// - 원거리 적이 옮겨 갈 자리를 고른다: 주변 NavMesh 점을 뽑아 위협 쪽에서 보이는지·가려지는지를 선 검사로 확인한다
// - 자리 바꾸기(위협이 보이는 다른 각도), 사선에서 벗어나기(가려지는 자리), 엄폐(가려지고 곁에서 쏠 수 있는 자리)에 쓴다
// - 가려짐은 시야(Visibility)와 총알(Weapon 채널)이 둘 다 막혀야 인정한다. 덤불처럼 보이지만 않는 곳은 엄폐가 아니다
// - 가는 길이 위협 쪽에서 얼마나 드러나는지 재서 덜 드러나는 자리를 고른다. 다른 원거리 적이 있거나 가고 있는 자리는 피한다
// - 보이지 않는 점을 쏠 수 있는 자리(제압 사격): 총알이 그 점이나 그 앞 엄폐물에 닿고, 사선 가까이 아군이 없는 자리
// - 사선 위 아군 판정(아군 = 내 기억이 적대로 보지 않는 살아 있는 다른 폰)
// EQS 없이 한 번에 동기 계산한다. 행동을 시작할 때 한 번 부르고, 쓸 만한 후보를 몇 개 찾으면 더 보지 않는다.
#pragma once

#include "CoreMinimal.h"

class APawn;
class AActor;
class UWorld;

namespace PDRangedPositionQuery
{
	enum class EGoal : uint8
	{
		/** 위협 쪽에서 보이는(사선이 있는) 자리. 지금 자리와 다른 각도를 고른다. */
		SeeThreat,
		/** 위협 쪽에서 머리·가슴이 가려지는 자리. */
		HideFromThreat,
		/** 위협 쪽에서 가려지고, 일어서거나 옆으로 한 걸음 나가면 쏠 수 있는 자리. */
		Cover,
		/** 선 채로 ThreatEye(보이지 않는 점)를 쏘면 총알이 그 점이나 그 앞 PointHitRadius 안 엄폐물에 닿는 자리. */
		FireAtPoint,
	};

	/** 엄폐에서 내미는 방법. */
	enum class EPeek : uint8
	{
		/** 웅크려 숨었다가 일어선다(낮은 엄폐). */
		Stand,
		/** 위협을 바라볼 때 왼쪽으로 한 걸음 나간다. */
		Left,
		Right,
	};

	/** 한 자리의 엄폐 판정. */
	struct FCoverInfo
	{
		/** 서서도 가려진다. */
		bool bHiddenStanding = false;
		/** 웅크려야 가려진다(낮은 엄폐). */
		bool bHiddenCrouched = false;
		bool bCanPeekStand = false;
		bool bCanPeekLeft = false;
		bool bCanPeekRight = false;
		/** 옆으로 내밀 때 설 자리(NavMesh 위). */
		FVector PeekLeft = FVector::ZeroVector;
		FVector PeekRight = FVector::ZeroVector;

		bool IsHidden() const { return bHiddenStanding || bHiddenCrouched; }
		bool CanPeek() const { return bCanPeekStand || bCanPeekLeft || bCanPeekRight; }
		bool CanPeek(const EPeek Peek) const
		{
			return Peek == EPeek::Stand ? bCanPeekStand : (Peek == EPeek::Left ? bCanPeekLeft : bCanPeekRight);
		}
	};

	struct FRequest
	{
		const APawn* Pawn = nullptr;
		/** 선 검사에서 무시한다(위협 본인의 몸). */
		const AActor* Threat = nullptr;
		FVector ThreatEye = FVector::ZeroVector;
		EGoal Goal = EGoal::SeeThreat;
		float MinDistance = 150.0f;
		float MaxDistance = 500.0f;
		int32 Samples = 14;
		/** 실제 경로 길이가 직선거리의 이 배수를 넘으면 버린다. */
		float MaxDetourRatio = 1.8f;
		/** 참이면 위협 쪽으로 다가가는 자리를 피한다. */
		bool bAvoidApproach = true;
		/** 웅크려서 숨는 것을 허용한다(웅크림 높이로 가려지면 인정). */
		bool bAllowCrouchedHide = true;
		/** 다른 원거리 적이 있거나 가고 있는 자리에서 이 반경 안은 피한다. */
		float AllyClearance = 120.0f;
		/** 위협까지 거리의 변화(새 자리 - 지금 자리) 허용 범위. 다가가기는 최대값을 음수로, 물러나기는 최소값을 양수로 둔다. */
		float DistanceChangeMin = -1.0e6f;
		float DistanceChangeMax = 1.0e6f;
		/** 위협에서 본 방향이 지금 자리와 이만큼 이상 달라야 한다(측면). */
		float MinFlankDegrees = 0.0f;
		/** 0~1. 위협에서 본 방향이 많이 바뀌는 자리를 좋게 친다. */
		float FlankPreference = 0.0f;
		/**
		 * 0이 아니면 위협에서 지금 자리로 그은 선의 한쪽 자리만 쓴다. 부호는 (지금 자리 - 위협) × (후보 - 위협)의 수평 외적 부호다
		 * (GetFlankSide로 같은 방식으로 잰 동료 쪽의 반대 부호를 넣으면 반대쪽으로 돈다).
		 */
		float FlankSide = 0.0f;
		/** Cover: 참이면 내밀 수 있는 자리만 쓴다. 거짓이면 숨기만 하는 자리도 쓰되 낮게 친다. */
		bool bRequirePeek = true;
		/** 0보다 크면 가는 길이 위협 쪽에서 보이는 비율에 이 값을 곱해 점수에서 뺀다. */
		float ExposurePenalty = 0.0f;
		/** 가려짐 판정에서 위협의 눈 좌우로 이만큼 비킨 두 점에서도 가려져야 한다(위치를 정확히 모를 때). 0이면 한 점만 본다. */
		float ThreatSpread = 0.0f;
		/** 후보를 이 점 둘레에서 뽑는다(Min~MaxDistance). 비우면 Pawn 발밑이다. 경로는 늘 Pawn에서 잰다. */
		TOptional<FVector> Origin;
		/** FireAtPoint: 총알이 ThreatEye까지 가지 못해도 맞는 곳이 ThreatEye에서 이 거리 안이면(그 앞 엄폐물) 된다. */
		float PointHitRadius = 0.0f;
		/**
		 * LineClearance가 0보다 크면 선 채 눈에서 ThreatEye로 그은 사선(너머 LineOvershoot까지) 가까이 LinePoints가 있는 자리를 버린다(아군 사선).
		 * 허용 거리는 LineClearance + 거리(m) × LineClearancePerMeter다.
		 */
		TArray<FVector> LinePoints;
		float LineClearance = 0.0f;
		float LineClearancePerMeter = 0.0f;
		float LineOvershoot = 0.0f;
		/** 선 검사에서 더 무시할 액터(아군 몸: 아군은 LinePoints로 따로 본다). */
		TArray<const AActor*> IgnoredActors;
	};

	struct FResult
	{
		FVector Location = FVector::ZeroVector;
		/** 웅크려야 가려진다(HideFromThreat·Cover). */
		bool bNeedsCrouch = false;
		float PathLength = 0.0f;
		/** 가는 길 중 위협 쪽에서 보이는 비율(0~1). 재지 않았으면 -1. */
		float PathExposure = -1.0f;
		/** Cover의 엄폐 판정. */
		FCoverInfo Cover;
	};

	/** 조건에 맞는 자리 중 가장 좋은 곳. 없으면 false. */
	bool Find(const FRequest& Request, FResult& OutResult);

	/** From(발밑)에 선 사람의 Height 높이 눈에서 ThreatEye까지 시야가 트였는가(Visibility). */
	bool IsVisibleFrom(const UWorld& World, const FVector& From, float Height, const FVector& ThreatEye,
		const APawn* Pawn, const AActor* Threat);
	/** 시야와 총알이 둘 다 트였다(보이고 쏠 수 있다). */
	bool IsShootableFrom(const UWorld& World, const FVector& From, float Height, const FVector& ThreatEye,
		const APawn* Pawn, const AActor* Threat);
	/** 시야와 총알이 둘 다 막혔다(가려진다). */
	bool IsCoveredFrom(const UWorld& World, const FVector& From, float Height, const FVector& ThreatEye,
		const APawn* Pawn, const AActor* Threat);
	/**
	 * Feet(발밑) 자리의 엄폐 판정. bWithPeeks면 내밀 자리까지 찾는다.
	 * ThreatSpread > 0이면 가려짐은 ThreatEye와 그 좌우로 ThreatSpread만큼 비킨 두 점 모두에서 확인한다(내밀기는 ThreatEye만 본다).
	 */
	FCoverInfo EvaluateCover(const APawn& Pawn, const FVector& Feet, const FVector& ThreatEye, const AActor* Threat, bool bWithPeeks = true,
		float ThreatSpread = 0.0f);
	/** 발밑에서 서 있는 눈 높이와 웅크린 눈 높이. */
	void GetEyeHeights(const APawn& Pawn, float& OutStanding, float& OutCrouched);

	/** 위협(ThreatPoint)에서 From으로 그은 선을 기준으로 Point가 어느 쪽인지: +1, -1, 거의 선 위면 0. FRequest::FlankSide와 같은 부호다. */
	float GetFlankSide(const FVector& ThreatPoint, const FVector& From, const FVector& Point);

	/**
	 * 사선에서 비켜야 할 아군의 몸 중심. 아군은 Pawn의 위협 기억이 적대로 보지 않는(기억이 없으면 플레이어가 아닌) 살아 있는 다른 폰이다.
	 * Threat는 넣지 않는다. OutActors를 주면 그 폰들을 담는다(선 검사에서 무시할 때 쓴다).
	 */
	void GatherFriendlyLinePoints(const APawn& Pawn, const AActor* Threat, TArray<FVector>& OutPoints, TArray<const AActor*>* OutActors = nullptr);
	/**
	 * Eye에서 Point로 그은 사선(Point 너머 Overshoot까지) 가까이 Points 중 하나가 있는가.
	 * 수평 거리가 Clearance + 사선을 따라 잰 거리(m) × ClearancePerMeter 안이고 높이 차가 몸 높이 안이면 걸린다. 눈 바로 옆(30cm 안)은 보지 않는다.
	 */
	bool IsLineNearPoints(const FVector& Eye, const FVector& Point, TConstArrayView<FVector> Points, float Clearance, float ClearancePerMeter,
		float Overshoot, FVector* OutPoint = nullptr);
	/** Eye에서 Point로 쏘면 총알(Weapon 채널)이 Point에 닿거나, 맞는 곳이 Point에서 HitRadius 안인가. Threat와 Ignored는 무시한다. */
	bool CanShootPoint(const APawn& Pawn, const FVector& Eye, const FVector& Point, float HitRadius, const AActor* Threat,
		TConstArrayView<const AActor*> Ignored);

	/**
	 * Center 둘레 Radius 안에서 Searcher 눈에 보이지 않는(사람이 서거나 웅크려 숨을 수 있는) NavMesh 자리를 고른다.
	 * Searcher에게서 가까운 순으로, 서로 MinSeparation 넘게 떨어진 곳만 MaxSpots개까지. 수색할 때 확인할 곳이다.
	 */
	void FindHidingSpots(const APawn& Searcher, const FVector& Center, float Radius, int32 MaxSpots, TArray<FVector>& OutSpots,
		float MinSeparation = 250.0f);
}
