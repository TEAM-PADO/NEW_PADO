// 포함 기능
// - 투척 좀비가 던지는 돌: 서버에서 포물선으로 날아가 처음 막히는 곳에서 사라진다
// - 맞은 대상이 플레이어면 좀비 근접 공격과 같은 피해 함수로 한 번 피해(관통력 포함)
// - 좀비는 통과, 위치는 서버 복제 + 클라이언트 보간(외형은 BP에서 메시 교체)
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDZombieProjectile.generated.h"

class APDZombie;
class UProjectileMovementComponent;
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

	UFUNCTION()
	void HandleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
		FVector NormalImpulse, const FHitResult& Hit);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Projectile")
	TObjectPtr<USphereComponent> Collision;
	/** 외형. 기본은 임시 도형이다(BP에서 돌 메시로 교체). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Projectile")
	TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Zombie|Projectile")
	TObjectPtr<UProjectileMovementComponent> Movement;

	/** 아무 데도 맞지 않은 돌이 남지 않게 하는 수명. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Zombie|Projectile", meta=(ClampMin="0.1", Units="s"))
	float LifeSeconds = 6.0f;

private:
	TWeakObjectPtr<APDZombie> Source;
	float Damage = 0.0f;
	float Penetration = 0.0f;
	bool bHitHandled = false;
};
