// 포함 기능
// - 옥토 돌 투척의 돌 하나(서버가 만들고 복제). 솟음 → 바닥 대기 → 손에 듦 → 포물선 비행 → 꽂힘(엄폐물) → 사라짐.
// - 상태는 서버가 정하고 복제한다. 각 기기는 복제된 상태·시작 서버 시각으로 솟는 높이·비행 위치·부착·FX를 맞춘다(이동 복제 없음).
// - 비행 충돌은 서버만 검사한다(돌 반경 구, 월드·Pawn, 옥토와 아직 바닥에 있는 돌 무시). 처음 막힌 곳에 꽂히고 옥토 공격 컴포넌트가 범위 피해를 준다.
// - 메시 충돌은 BP 메시 설정을 따르되, 기본은 모든 채널 Block(카메라 제외)이라 Pawn·총알(Weapon)을 막는다. 손에 든 동안은 충돌을 끈다.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/NetSerialization.h"
#include "PDOctoRock.generated.h"

class APDOcto;
class UFXSystemComponent;
class UPDOctoConfigData;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class EPDOctoRockPhase : uint8
{
	None,
	/** 바닥 아래에서 솟아오르는 중. 충돌은 켜져 있다. */
	Rising,
	/** 바닥에 서서 집히기를 기다린다. */
	Ground,
	/** 옥토 손에 들렸다(충돌 없음). */
	Held,
	/** 포물선으로 날아간다. */
	Flying,
	/** 처음 막힌 곳에 꽂혀 엄폐물로 남았다. */
	Embedded,
	/** 사라짐(FX 뒤 곧 제거). */
	Gone
};

USTRUCT(BlueprintType)
struct FPDOctoRockState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	EPDOctoRockPhase Phase = EPDOctoRockPhase::None;

	UPROPERTY(BlueprintReadOnly)
	float PhaseStartServerTime = 0.0f;

	/** Rising·Ground: 바닥 위치. Flying: 출발 위치. Embedded: 꽂힌 위치. */
	UPROPERTY(BlueprintReadOnly)
	FVector_NetQuantize Location = FVector::ZeroVector;

	/** Flying: 날아가는 방향(단위). */
	UPROPERTY(BlueprintReadOnly)
	FVector_NetQuantizeNormal Direction = FVector::ForwardVector;

	/** Flying: 출발 속도. 각 기기가 출발 위치·속도·중력·시작 서버 시각으로 같은 포물선을 그린다. */
	UPROPERTY(BlueprintReadOnly)
	FVector_NetQuantize10 Velocity = FVector::ZeroVector;

	/** Embedded: 꽂힘 범위 피해를 받은 플레이어(적중 FX 위치). 최대 4명. */
	UPROPERTY(BlueprintReadOnly)
	TArray<TObjectPtr<AActor>> HitActors;
};

UCLASS()
class PADO_API APDOctoRock : public AActor
{
	GENERATED_BODY()

public:
	APDOctoRock();

	EPDOctoRockPhase GetPhase() const { return State.Phase; }
	bool IsOnGround() const { return State.Phase == EPDOctoRockPhase::Rising || State.Phase == EPDOctoRockPhase::Ground; }
	bool IsGone() const { return State.Phase == EPDOctoRockPhase::Gone || State.Phase == EPDOctoRockPhase::None; }

	// ---- 서버 ----
	/** 바닥 위치 GroundLocation에서 솟기 시작한다. RiseSeconds 뒤 바닥 대기로 넘어간다. */
	void BeginRising(const FVector& GroundLocation, float RiseSeconds);
	/** 옥토 손 소켓에 든다(메시는 바닥 자리에서 손까지 잠깐 끌려온다). */
	void Hold();
	/** 지금 위치에서 Goal에 닿는 포물선 비행을 시작한다(꼭대기 높이·중력은 설정). IgnoredActors는 비행 충돌 검사에서 무시한다(아직 바닥에 있는 돌 등). */
	void Launch(const FVector& Goal, const TArray<AActor*>& IgnoredActors);
	/** FX와 함께 사라진다(유지 시간 끝·정리). */
	void Despawn();

	/** Start에서 Goal에 닿는 출발 속도. 꼭대기는 둘 중 높은 쪽보다 ArcHeight 위다. */
	static FVector ComputeLaunchVelocity(const FVector& Start, const FVector& Goal, float ArcHeight, float Gravity);
	/** Start에서 Goal 높이까지 같은 포물선(ComputeLaunchVelocity)으로 나는 시간. */
	static float ComputeFlightTime(const FVector& Start, const FVector& Goal, float ArcHeight, float Gravity);
	/** 출발 뒤 Time초의 포물선 위치. */
	static FVector GetArcPoint(const FVector& Start, const FVector& Velocity, float Gravity, float Time);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDOctoThrowTest;
	friend class FPDOctoZombieDropTest;
#endif
	virtual void PostInitializeComponents() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Octo")
	TObjectPtr<USceneComponent> Root;

	/** 돌 메시. BP에서 메시·머티리얼·크기를 정한다. 솟는 연출은 이 메시만 아래에서 올린다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Octo")
	TObjectPtr<UStaticMeshComponent> Mesh;

private:
	APDOcto* GetOcto() const;
	const UPDOctoConfigData& GetConfig() const;
	float GetServerTime() const;
	void SetState(EPDOctoRockPhase Phase, const FVector& Location, const FVector& Direction);
	UFUNCTION()
	void OnRep_State(const FPDOctoRockState& PreviousState);
	/** 상태에 맞춰 위치·부착·충돌·보이기·FX를 맞춘다(모든 기기). */
	void ApplyState(const FPDOctoRockState& PreviousState);
	void UpdateFlightServer(float DeltaSeconds);
	/** 비행 한 구간을 돌 반경으로 검사한다. 옥토·놓을 때 무시한 액터·좀비는 통과한다. 막히면 참. */
	bool SweepFlight(const FVector& From, const FVector& To, FHitResult& OutHit) const;
	/** 서버: 꽂힌다. Impact는 막힌 순간 돌 중심, 꽂힌 돌은 그 아래 바닥에 놓는다. */
	void Embed(const FVector& Impact);
	void StopAttachedFX();
	float GetPhaseElapsed() const;
	/** 든 돌 메시 위치: 잡은 직후에는 바닥 자리에서 손으로 끌려오고, 그 뒤에는 손 소켓을 따른다(작은 돌은 손 쪽으로 당김). */
	void UpdateHeldMesh();

	UPROPERTY(ReplicatedUsing=OnRep_State)
	FPDOctoRockState State;

	TArray<TWeakObjectPtr<AActor>> FlightIgnored;
	FVector MeshBaseLocation = FVector::ZeroVector;
	FRotator MeshBaseRotation = FRotator::ZeroRotator;
	/** 손에 들기 직전 메시의 월드 변환(끌려오는 연출의 시작점). 바닥에서 집지 않았으면 없다. */
	TOptional<FTransform> HeldFrom;
	FTimerHandle PhaseTimer;
	TWeakObjectPtr<UFXSystemComponent> IdleFX;
	TWeakObjectPtr<UFXSystemComponent> TrailFX;
	/** 날아가는 동안 메시가 도는 축(던질 때 기기마다 무작위). */
	FVector SpinAxis = FVector::UpVector;
};
