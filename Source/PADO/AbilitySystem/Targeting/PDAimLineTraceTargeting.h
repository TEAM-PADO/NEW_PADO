#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "PADO/AbilitySystem/Interface/PDAimStateProvider.h"
#include "PADO/AbilitySystem/Targeting/PDActionTargeting.h"
#include "PDAimLineTraceTargeting.generated.h"

UENUM(BlueprintType)
enum class EPDAimTraceOrigin : uint8
{
	SourceActor,
	SourceViewPoint,
	ItemSocket
};

/**
 * Pawn 조준 방향으로 선형 판정을 수행하는 PADO 총기용 Targeting이다.
 *
 * 3인칭 사격이라 두 번 판정한다. 1단계는 시선을 따라 화면 중앙이 가리키는 조준점을
 * 찾고, 2단계는 시작점(총구 등)에서 그 조준점을 향해 쏜다. 두 단계 모두 ShotTraceChannel을
 * 쓴다. 기본 Weapon 채널은 캐릭터 캡슐을 지나고 메시의 물리 몸체에서 멈추므로,
 * 팔다리에 맞으면 명중이고 캡슐 안이라도 몸이 없는 곳은 빗나간다.
 */
UCLASS(meta = (DisplayName = "Aim Line Trace Targeting"))
class PADO_API UPDAimLineTraceTargeting : public UPDInstantActionTargeting
{
	GENERATED_BODY()

public:
	UPDAimLineTraceTargeting();

	virtual bool Validate(FString& OutError) const override;
	virtual bool ProducesHitResults() const override { return true; }
	virtual bool ProducesShotResult() const override { return true; }
	virtual void GatherTargets(
		const FPDActionTargetingContext& Context,
		FPDActionTargetingResult& OutResult) const override;

	/** 아래 맵에 없는 조준 단계는 이 값을 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trace")
	EPDAimTraceOrigin TraceOrigin = EPDAimTraceOrigin::SourceViewPoint;

	/**
	 * 조준 단계별 시작점 재정의다.
	 * 비워 두면 언제나 TraceOrigin을 쓴다. 카메라 기준으로만 나가야 하는
	 * 스킬은 비워 두고, 총기는 견착에만 ItemSocket을 지정하는 식으로 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trace")
	TMap<EPDAimState, EPDAimTraceOrigin> OriginByAimState;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Trace",
		meta = (EditCondition = "TraceOrigin == EPDAimTraceOrigin::ItemSocket"))
	FName ItemSocketName = TEXT("Muzzle");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trace")
	FVector OriginOffset = FVector::ZeroVector;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Trace",
		meta = (ClampMin = "1.0", Units = "cm"))
	float TraceDistance = 10000.0f;

	/**
	 * 탄이 부딪히는 채널이다. 조준점 판정과 발사 판정이 함께 쓴다.
	 * 처음 막힌 것이 대상(TargetObjectTypes)이면 맞힌 것이고, 아니면 가림이다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trace")
	TEnumAsByte<ETraceTypeQuery> ShotTraceChannel;

	/** 탄을 막은 컴포넌트가 이 Object Type이면 대상으로 본다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Filter")
	TArray<TEnumAsByte<EObjectTypeQuery>> TargetObjectTypes;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Filter")
	TSubclassOf<AActor> TargetActorClass;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Filter",
		meta = (ClampMin = "1", ClampMax = "32"))
	int32 MaxTargets = 1;

	/** 끄면 대상이 아닌 것에 막혀도 탄이 지나가서 벽 너머 대상도 맞힌다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Obstruction")
	bool bRequireUnobstructedPath = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Debug")
	bool bDrawDebugTrace = false;

	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Debug",
		meta = (EditCondition = "bDrawDebugTrace", ClampMin = "0.0", Units = "s"))
	float DebugDrawDuration = 0.5f;

private:
	EPDAimTraceOrigin ResolveOriginForAimState(
		const FPDActionTargetingContext& Context) const;

	/**
	 * 화면 중앙이 가리키는 지점이다. 2단계 판정의 목표점이 된다.
	 * OutViewStart는 시선 위에서 사수의 몸과 같은 깊이로 앞당긴 지점이다.
	 */
	bool ResolveAimPoint(
		const FPDActionTargetingContext& Context,
		const UWorld& World,
		const FCollisionQueryParams& QueryParams,
		FVector& OutViewStart,
		FRotator& OutAimRotation,
		FVector& OutAimPoint) const;

	bool ResolveTrace(
		const FPDActionTargetingContext& Context,
		const UWorld& World,
		const FCollisionQueryParams& QueryParams,
		FVector& OutStart,
		FVector& OutEnd) const;
};
