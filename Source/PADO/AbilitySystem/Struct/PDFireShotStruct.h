#pragma once

#include "CoreMinimal.h"
#include "Engine/HitResult.h"
#include "Engine/NetSerialization.h"
#include "GameplayAbilitySpecHandle.h"
#include "PDFireShotStruct.generated.h"

class AActor;
class UPhysicalMaterial;
class UPrimitiveComponent;

/** 한 발이 관여한 대상 하나다. 서버는 다시 추적하지 않고 이 값으로 결과를 적용한다. */
USTRUCT()
struct PADO_API FPDFireShotHitStruct
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AActor> Actor;

	UPROPERTY()
	TObjectPtr<UPrimitiveComponent> Component;

	UPROPERTY()
	FName BoneName;

	UPROPERTY()
	FVector_NetQuantize ImpactPoint = FVector::ZeroVector;

	UPROPERTY()
	FVector_NetQuantizeNormal ImpactNormal = FVector::ZeroVector;

	UPROPERTY()
	TObjectPtr<UPhysicalMaterial> PhysMaterial;

	/** Targeting이 충돌 결과를 줬는가. 범위 수집처럼 대상만 주는 방식이면 false다. */
	UPROPERTY()
	bool bHasHitResult = false;

	static FPDFireShotHitStruct Make(AActor* InActor, const FHitResult* Hit);
	FHitResult ToHitResult(const FVector& TraceStart, const FVector& TraceEnd) const;
};

/**
 * 한 발이 그은 판정 선 하나다. 산탄 무기는 한 발에 산탄 수만큼 있고, 나머지
 * 총기는 하나다. 맞은 대상과 머리/몸통은 선마다 따로 판정한다.
 */
USTRUCT()
struct PADO_API FPDFireShotTraceStruct
{
	GENERATED_BODY()

	/** 판정 선분의 시작점이다. */
	UPROPERTY()
	FVector_NetQuantize TraceStart = FVector::ZeroVector;

	/** 이 선이 멈춘 곳이다. 막혔으면 표면, 빗나갔으면 사거리 끝이다. */
	UPROPERTY()
	FVector_NetQuantize ShotEnd = FVector::ZeroVector;

	UPROPERTY()
	FVector_NetQuantizeNormal ImpactNormal = FVector::ZeroVector;

	UPROPERTY()
	TObjectPtr<UPhysicalMaterial> PhysMaterial;

	UPROPERTY()
	bool bBlockingHit = false;

	/** Targeting이 이 선이 멈춘 곳을 만들었는가. 선을 긋는 방식만 만든다. */
	UPROPERTY()
	bool bHasShotResult = false;

	/** 이 선에 관여한 대상이다. 수집 순서 그대로이며, 충돌 결과가 있는 첫 항목이 첫 명중이다. */
	UPROPERTY()
	TArray<FPDFireShotHitStruct> Hits;

	void SetShotResult(const FHitResult& ShotResult);

	/** 이 선이 멈춘 곳의 결과다. 대상에 맞아 멈췄으면 그 대상이 함께 실리고, 벽 등에 막혔으면 Actor가 없다. */
	FHitResult MakeShotResult() const;
};

/**
 * 쏜 머신이 판정한 한 발이다. 서버는 이것을 그대로 적용하고 관찰자에게 전달한다.
 * 탄약 소비, 막힘, 지연 한계는 발 단위로 한 번 판단해 모든 판정 선에 같이 적용한다.
 *
 * 발사 시각은 싣지 않는다. 받는 쪽이 쓸 곳이 없다. 명중 인정 한계는 서버가 잰
 * 핑으로 판단하고, 관찰자는 도착하는 대로 보여 준다.
 */
USTRUCT()
struct PADO_API FPDFireShotStruct
{
	GENERATED_BODY()

	/**
	 * Ability Spec 안의 발 번호다. 1부터 증가한다. 탄약 예측 보정과 몇 발마다
	 * 재생하는 연출이 쓰며, 모든 머신이 같은 값을 본다.
	 */
	UPROPERTY()
	int32 ShotIndex = 0;

	/**
	 * 이 발의 관통력이다. 연출이 방어구 막힘을 판정할 때만 쓴다. 장전 탄종은 소유자에게만
	 * 복제되므로 관찰자는 이 값으로 받는다. 서버는 피해에 이 값을 쓰지 않고 자기 탄창에서
	 * 구하며, 관찰자에게 보낼 때 서버 값으로 덮어쓴다.
	 */
	UPROPERTY()
	int32 ArmorPenetration = 0;

	/** 이 발의 판정 선이다. 산탄 수(PelletsPerShot)만큼 있다. */
	UPROPERTY()
	TArray<FPDFireShotTraceStruct> Traces;
};

/** 한 번에 보내는 발 묶음이다. 한 묶음은 한 Ability Spec에서만 나온다. */
USTRUCT()
struct PADO_API FPDFireShotBatchStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayAbilitySpecHandle AbilityHandle;

	/**
	 * 발을 쏜 Ability Source다. 무기 식별자이며, GA 인스턴스가 없는 관찰자는
	 * 여기서 Definition을 얻는다.
	 */
	UPROPERTY()
	TObjectPtr<UObject> SourceObject;

	UPROPERTY()
	TArray<FPDFireShotStruct> Shots;
};
