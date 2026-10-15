// 포함 기능
// - Blueprint에 배치한 Box·Sphere·Capsule 충돌을 공통 공격 판정으로 사용
// - 서버의 엄폐·선택적 전방 각도 검사와 공격당 플레이어 피해 1회 제한
// - 이동하는 충돌 영역의 프레임 사이 통과 판정
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDBossAttackHitbox.generated.h"

class APDBossCharacterBase;
class UPrimitiveComponent;
class USceneComponent;
class UShapeComponent;
struct FHitResult;

/** 공격마다 새로 생성한다. BP 자식에 원하는 Shape Collision을 추가한다. */
UCLASS(Blueprintable)
class PADO_API APDBossAttackHitbox : public AActor
{
	GENERATED_BODY()

public:
	APDBossAttackHitbox();

	/** 소유 보스가 서버에서 호출한다. HalfAngleDegrees=0이면 각도 제한이 없다. */
	void Configure(APDBossCharacterBase* InBoss, float InDamage, float HalfAngleDegrees = 0.0f);
	/** BP에 Shape Collision이 없으면 false. */
	bool ActivateDamage();
	void DeactivateDamage();
	/** 이동 직후 호출하면 같은 프레임의 빠른 통과도 판정한다. */
	void RefreshDamage();

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 도약 착지처럼 보스 위치와 다른 곳에서 판정할 때 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hitbox")
	bool bUseBossAsSightOrigin = true;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hitbox", meta=(ClampMin="0.0"))
	float SightOriginHeight = 80.0f;

private:
	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);
	void SampleCurrentOverlaps();
	void SampleTravelledSpace();
	void TryDamage(AActor* Candidate);
	bool HasClearSight(const AActor* Candidate) const;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> SceneRoot;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UShapeComponent>> DamageShapes;
	TArray<FVector> PreviousShapeLocations;
	TSet<TWeakObjectPtr<AActor>> DamagedActors;
	TWeakObjectPtr<APDBossCharacterBase> Boss;
	float Damage = 0.0f;
	float MaxHalfAngleDegrees = 0.0f;
	bool bActive = false;
};
