// 포함 기능
// - 투척 좀비가 던지는 돌: 서버에서 포물선으로 날아가 처음 막히는 곳에서 사라진다
// - 맞은 대상이 플레이어면 좀비 근접 공격과 같은 피해 함수로 한 번 피해(관통력 포함)
// - 좀비는 통과, 위치는 서버 복제 + 클라이언트 보간(외형은 BP에서 메시 교체)
// - 날아가는 동안 외형만 기기마다 무작위 축으로 회전(연출, 복제 없음)
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDZombieProjectile.generated.h"

class APDZombie;
class UProjectileMovementComponent;
class USceneComponent;
class USphereComponent;
class UStaticMeshComponent;

UCLASS()
class PADO_API APDZombieProjectile : public AActor
{
	GENERATED_BODY()

public:
	APDZombieProjectile();

	/** 서버에서 생성 직후 한 번 호출한다. 던진 좀비와 다른 좀비는 통과한다. */
	void Launch(APDZombie& Thrower, const FVector& Velocity, float InDamage, float InPenetration);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FPDZombieThrowTest;
#endif
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** 클라이언트: 복제 위치를 바로 대입하지 않고 보간 목표만 옮겨 외형 기준점(VisualRoot)이 부드럽게 따라가게 한다. */
	virtual void PostNetReceiveLocationAndRotation() override;

	UFUNCTION()
	void HandleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
		FVector NormalImpulse, const FHitResult& Hit);
	/** 서버: 처리한 피격 없이 이동이 멈췄으면(던진 뒤 나온 좀비에 돌이 먼저 부딪힘) 공중에 남지 않게 없앤다. */
	UFUNCTION()
	void HandleStop(const FHitResult& ImpactResult);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Projectile")
	TObjectPtr<USphereComponent> Collision;
	/** 외형의 기준점. 클라이언트는 이 점을 복제 위치 사이로 보간하고, 그 아래 Mesh는 따로 회전한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Projectile")
	TObjectPtr<USceneComponent> VisualRoot;
	/** 외형. 기본은 임시 도형이다(BP에서 돌 메시로 교체). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Projectile")
	TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Projectile")
	TObjectPtr<UProjectileMovementComponent> Movement;

	/** 아무 데도 맞지 않은 돌이 남지 않게 하는 수명. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Projectile", meta=(ClampMin="0.1", Units="s"))
	float LifeSeconds = 6.0f;
	/** 날아가는 동안 외형이 도는 속도. 축은 기기마다 무작위. 0이면 돌지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Projectile", meta=(ClampMin="0.0", Units="deg"))
	float SpinDegreesPerSecond = 720.0f;

private:
	/**
	 * 서버: 이 좀비와 돌이 서로 막지 않게 한다. 돌의 이동 무시는 한쪽 방향이라, 좀비 캡슐도 돌을 무시하게 해
	 * 좀비가 날아오는 돌로 걸어 들어와도 막히거나(멈칫) 돌이 사라지지 않게 한다. 돌이 사라질 때 되돌린다(EndPlay).
	 */
	void IgnoreZombie(APDZombie& Zombie);
	/** 돌을 무시하게 바꾼 좀비 캡슐. 돌이 사라질 때 무시를 푼다. */
	TArray<TWeakObjectPtr<UPrimitiveComponent>> IgnoringComponents;
	FVector SpinAxis = FVector::UpVector;
	TWeakObjectPtr<APDZombie> Source;
	float Damage = 0.0f;
	float Penetration = 0.0f;
	bool bHitHandled = false;
};
