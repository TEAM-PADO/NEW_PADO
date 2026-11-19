#pragma once

#include "CoreMinimal.h"
#include "PDAICoverTypes.generated.h"

UENUM(BlueprintType)
enum class EPDAICoverPosture : uint8
{
	Standing,
	Crouching
};

/**
 * 엄폐 가림 판정의 대표 검사점 6개(머리·몸통 중앙, 좌우 팔꿈치 부근, 좌우 무릎 부근). 관절 중심이 아니라 몸이 드러나는지 보는 위치다.
 * 높이는 후보 발밑에서 해당 자세 캡슐 전체 높이(스케일 적용)에 대한 비율, 좌우 폭은 몸 중심선에서의 거리(cm, 캡슐 스케일만 곱한다)다.
 * 좌우는 위협을 정면으로 바라보는 몸 기준이다(교전 중 컨트롤러가 표적에 초점을 두고 몸을 돌린다).
 */
USTRUCT(BlueprintType)
struct FPDAICoverProbeLayout
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", ClampMax="1.0")) float HeadHeightRatio = 0.9f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", ClampMax="1.0")) float TorsoHeightRatio = 0.5f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", ClampMax="1.0")) float ElbowHeightRatio = 0.6f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", Units="cm")) float ElbowHalfWidthCm = 35.0f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", ClampMax="1.0")) float KneeHeightRatio = 0.28f;
	UPROPERTY(EditAnywhere, Category="Cover", meta=(ClampMin="0.0", Units="cm")) float KneeHalfWidthCm = 15.0f;
};

USTRUCT(BlueprintType)
struct FPDAICoverSelection
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") FVector HideLocation = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") FVector FireLocation = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") EPDAICoverPosture HidePosture = EPDAICoverPosture::Standing;
};

class UPrimitiveComponent;

enum class EPDAICoverSearchStatus : uint8 { Idle, Searching, Ready, Failed };

/** 후보 평가 중에만 사용하는 값이다. 런타임 엄폐 위치/StateTree 바인딩은 변경하지 않는다. */
struct FPDAICoverRouteEvaluation
{
	float Length = 0.0f;
	float ExposedLength = 0.0f;
	float NearestThreatDistance = 0.0f;
	float Score = 0.0f;
};

/**
 * 이미 고른 엄폐의 유지 상태. 엄폐를 확정할 때 기준을 저장하고, 유지 중 재검사에서 가려질 때마다 갱신한다.
 * 엄폐·표적이 바뀌면 Reset으로 지워 이전 노출 시간을 넘기지 않는다.
 */
struct FPDAICoverHoldState
{
	/** 연속 노출이 시작된 월드 시각. 노출이 아니면 음수. */
	float ExposedSince = -1.0f;
	/** 마지막으로 가려졌다고 확인한(또는 확정 시점의) 위협 위치. */
	TOptional<FVector> HiddenThreatEye;
	/** 그때 6개 검사점을 실제로 가린 컴포넌트. 사라지거나 더 이상 막지 않으면 엄폐물 소실로 본다. */
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Blockers;
	void Reset() { ExposedSince = -1.0f; HiddenThreatEye.Reset(); Blockers.Reset(); }
};
