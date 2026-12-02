#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Actor.h"
#include "PDBreakableActor.generated.h"

class UBoxComponent;
class UGeometryCollectionComponent;
class UNiagaraSystem;
class UPDAbilitySystemComponent;
class UPDCombatAttributeSet;
class UPDHealthAttributeSet;
class USoundBase;
class UStaticMeshComponent;
struct FPDDamageEvent;

/** 서버가 정한 파괴 상태다. 값들이 함께 도착하도록 묶어 복제한다. */
USTRUCT()
struct FPDBreakableReplicatedState
{
	GENERATED_BODY()

	UPROPERTY()
	bool bBroken = false;

	/** 깨뜨린 공격이 닿은 곳이다. 맞은 곳을 알 수 없는 피해(폭발)면 오브젝트 중심이다. */
	UPROPERTY()
	FVector_NetQuantize BreakPoint = FVector::ZeroVector;

	/** 깨뜨린 공격이 들어온 방향이다. 알 수 없으면 0이다. */
	UPROPERTY()
	FVector_NetQuantizeNormal BreakDirection = FVector::ZeroVector;

	/** 깨진 서버 시각이다. 늦게 받은 쪽은 조각·효과 없이 깨진 모습만 맞춘다. */
	UPROPERTY()
	double BrokenServerTime = 0.0;
};

/**
 * 공격으로 부서지는 오브젝트다. 총·근접·수류탄 피해를 캐릭터와 같은 GAS 경로로 받고,
 * 내구도가 다 닳으면 깨지기 전 메시를 숨기고 미리 조각낸 지오메트리 컬렉션을 흩뿌린다.
 *
 * 깨지기 전 메시의 충돌 오브젝트 타입은 Destructible이다. 총·근접 타기팅의 대상 목록에
 * Destructible이 있어야 피해가 들어간다. 수류탄은 이 클래스를 따로 모은다.
 * 메시·지오메트리 컬렉션·효과·소리·수치는 BP나 배치한 인스턴스의 디테일 패널에서 정한다.
 * 조각 물리는 각 머신이 연출로 재생하고 동기화하지 않는다. 조각 정리는 지오메트리 컬렉션 애셋의
 * Removal 설정을 따른다.
 */
UCLASS(Blueprintable)
class PADO_API APDBreakableActor : public AActor, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	APDBreakableActor();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void NotifyHit(UPrimitiveComponent* MyComp, AActor* Other, UPrimitiveComponent* OtherComp, bool bSelfMoved,
		FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "PD|Breakable")
	bool IsBroken() const { return BreakState.bBroken; }

	/** 깨지기 전 메시의 중심이다. 피벗이 가장자리에 있어도 폭발 거리와 가림을 이 점으로 잰다. */
	FVector GetBreakableCenter() const;

protected:
	/** 깨지기 전 모습이자 공격을 받는 충돌체다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Breakable")
	TObjectPtr<UStaticMeshComponent> IntactMesh;

	/**
	 * 깨진 뒤 흩어질 조각이다. 같은 메시를 프랙처 모드로 조각낸 지오메트리 컬렉션을 넣는다.
	 * 깨지기 전에는 게임에서 숨기고 충돌과 물리를 끈다. 에디터에서는 위치를 맞출 수 있게 보인다.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Breakable")
	TObjectPtr<UGeometryCollectionComponent> Fragments;

	/**
	 * 깨지기 전 메시의 경계 상자 전체를 막는 충돌이다. bBlockWholeBounds를 켜면 쓴다.
	 * 창문처럼 메시의 단순 충돌이 틀(창틀)에만 있고 유리 면에는 없을 때, 유리에 맞은 탄도 이 물체를 맞힌 것으로 치고
	 * 캐릭터도 깨지기 전 유리를 지나가지 못하게 한다. 깨지면 꺼진다.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Breakable")
	TObjectPtr<UBoxComponent> BoundsBlocker;

	/** 메시 경계 상자 전체를 충돌로 막는다(평평한 창문용). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Breakable")
	bool bBlockWholeBounds = false;

	/** 캐릭터가 빠르게(달려서) 부딪히면 몸으로 깨진다. 총에 맞아 깨질 때와 같은 연출이다. 기본은 꺼짐. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Breakable")
	bool bBreakOnPawnImpact = false;

	/** 몸으로 깨지는 최소 속도(cm/s)다. 걸어서 천천히 닿으면 깨지지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Breakable", meta = (ClampMin = "0", Units = "cm/s", EditCondition = "bBreakOnPawnImpact"))
	float PawnImpactSpeed = 450.0f;

	/** 서버에서 깨진 상태로 바꾸고 연출을 재생한다. 피해·몸통 박치기가 함께 쓴다. */
	void BreakAt(const FVector& Point, const FVector& Direction);
	/** bBreakOnPawnImpact: 빠르게 다가와 막힌 상자에 닿은 캐릭터가 있는지 짧은 간격으로 본다. 충돌 이벤트가 오지 않는 경우(이동 보정·파쿠르)도 잡는다. */
	void CheckPawnImpact();
	FTimerHandle PawnImpactTimer;

	void UpdateBoundsBlocker();

	UPROPERTY(VisibleAnywhere, Category = "PD|Breakable")
	TObjectPtr<UPDAbilitySystemComponent> AbilitySystem;

	UPROPERTY()
	TObjectPtr<UPDHealthAttributeSet> HealthAttributes;

	/** 피해 계산이 대상의 방어 등급을 읽는다. 이 오브젝트의 방어 등급은 0이다. */
	UPROPERTY()
	TObjectPtr<UPDCombatAttributeSet> CombatAttributes;

private:
	void HandleDamaged(const FPDDamageEvent& Event);

	UFUNCTION()
	void OnRep_BreakState();

	/** 복제된 상태를 이 머신에 반영한다. 한 번만 반영한다. */
	void ApplyBreakState();

	/** 벽·기둥에 박혀 놓인 경우, 겹친 스태틱 물체가 조각을 막지 않게 한다. 조각 물리를 켜기 전에 부른다. */
	void LetFragmentsLeaveEmbeddedGeometry();

	/** 조각을 부수고 밀어낸다. 물리를 켠 다음 틱에 부른다. */
	void LaunchFragments();

	double GetServerTime() const;

	/** 내구도다. 받은 피해의 합이 이 값에 닿으면 깨진다. */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Breakable",
		meta = (AllowPrivateAccess = "true", ClampMin = "1.0"))
	float Durability = 10.0f;

	/** 조각을 밀어내는 속도 변화량이다. */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Breakable|Fragments",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "cm/s"))
	float BreakImpulseStrength = 300.0f;

	/** 밀어내는 힘이 닿는 반경이다. 오브젝트 전체가 들어가게 잡는다. */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Breakable|Fragments",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "cm"))
	float BreakImpulseRadius = 200.0f;

	/**
	 * 밀어내는 중심을 맞은 곳에서 공격자 쪽으로 물리는 거리다. 0이면 맞은 곳에서 사방으로 퍼지고,
	 * 클수록 공격 방향으로 날아간다. 공격 방향을 모르는 피해(폭발)에는 쓰지 않는다.
	 */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Breakable|Fragments",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "cm"))
	float BreakImpulseOffset = 30.0f;

	/** 깨질 때 맞은 곳에서 공격 방향을 보고 재생한다. 비우면 재생하지 않는다. */
	UPROPERTY(EditAnywhere, Category = "PD|Breakable|Presentation", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UNiagaraSystem> BreakEffect;

	/** 깨질 때 맞은 곳에서 낸다. 비우면 내지 않는다. */
	UPROPERTY(EditAnywhere, Category = "PD|Breakable|Presentation", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USoundBase> BreakSound;

	UPROPERTY(ReplicatedUsing = OnRep_BreakState)
	FPDBreakableReplicatedState BreakState;

	/** 이 머신이 깨진 상태를 이미 반영했는가. */
	bool bBreakApplied = false;

	FDelegateHandle DamagedHandle;
};
