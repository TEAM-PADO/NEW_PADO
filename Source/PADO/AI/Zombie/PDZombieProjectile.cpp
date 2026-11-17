#include "PDZombieProjectile.h"

#include "PDZombie.h"
#include "PDZombieSubsystem.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieProjectile, Log, All);

namespace PDZombieProjectileRules
{
	constexpr float CollisionRadius = 12.0f;
	/** 임시 외형(엔진 기본 구, 지름 100cm)을 돌 크기로 줄이는 배율. */
	constexpr float PlaceholderMeshScale = 0.24f;
	/** 플레이어 투척물과 같은 충돌 설정: 지형·물체·캐릭터 캡슐에 막히고 총알·카메라·시야 추적은 통과한다. */
	const FName CollisionProfile(TEXT("PDProjectile"));
}

APDZombieProjectile::APDZombieProjectile()
{
	// 틱은 외형 회전에만 쓴다(전용 서버·회전 0이면 BeginPlay에서 끈다).
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	bReplicates = true;
	SetReplicateMovement(true);

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	SetRootComponent(Collision);
	Collision->InitSphereRadius(PDZombieProjectileRules::CollisionRadius);
	Collision->SetCollisionProfileName(PDZombieProjectileRules::CollisionProfile);
	Collision->SetGenerateOverlapEvents(false);
	Collision->SetNotifyRigidBodyCollision(true);
	Collision->SetCanEverAffectNavigation(false);
	Collision->OnComponentHit.AddDynamic(this, &ThisClass::HandleHit);

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(Collision);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(VisualRoot);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Placeholder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Placeholder.Succeeded())
	{
		Mesh->SetStaticMesh(Placeholder.Object);
		Mesh->SetRelativeScale3D(FVector(PDZombieProjectileRules::PlaceholderMeshScale));
	}

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->UpdatedComponent = Collision;
	Movement->bRotationFollowsVelocity = true;
	Movement->bShouldBounce = false;
	Movement->ProjectileGravityScale = 1.0f;
	Movement->InitialSpeed = 0.0f;
	Movement->MaxSpeed = 0.0f;
	Movement->bInterpMovement = true;
	Movement->bInterpRotation = true;
}

void APDZombieProjectile::BeginPlay()
{
	Super::BeginPlay();
	// 회전은 보이는 기기에서만 한다. 축은 기기마다 달라도 된다(연출).
	const bool bSpin = SpinDegreesPerSecond > 0.0f && GetNetMode() != NM_DedicatedServer;
	SetActorTickEnabled(bSpin);
	if (bSpin) SpinAxis = FMath::VRand();
	if (HasAuthority())
	{
		SetLifeSpan(LifeSeconds);
		return;
	}
	// 판정은 서버만 한다. 클라이언트는 복제된 위치 사이를 외형 기준점으로 보간한다(그 아래 메시 회전은 덮지 않는다).
	Movement->bSimulationEnabled = false;
	Movement->SetInterpolatedComponent(VisualRoot);
}

void APDZombieProjectile::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Mesh->AddLocalRotation(FQuat(SpinAxis, FMath::DegreesToRadians(SpinDegreesPerSecond * DeltaSeconds)));
}

void APDZombieProjectile::Launch(APDZombie& Thrower, const FVector& Velocity, const float InDamage, const float InPenetration)
{
	if (!HasAuthority()) return;
	Source = &Thrower;
	Damage = InDamage;
	Penetration = InPenetration;
	Collision->IgnoreActorWhenMoving(&Thrower, true);
	if (const UPDZombieSubsystem* Zombies = UPDZombieSubsystem::Get(this))
	{
		for (const TWeakObjectPtr<APDZombie>& Entry : Zombies->GetZombies())
		{
			if (APDZombie* Other = Entry.Get()) Collision->IgnoreActorWhenMoving(Other, true);
		}
	}
	Movement->Velocity = Velocity;
	Movement->UpdateComponentVelocity();
}

void APDZombieProjectile::HandleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	FVector NormalImpulse, const FHitResult& Hit)
{
	if (!HasAuthority() || bHitHandled) return;
	bHitHandled = true;
	// 활동 가능한 플레이어만 맞는다(빈사자는 근접 공격과 달리 맞지 않는다 — 소생할 틈). 던진 좀비가 사라졌으면 피해 없이 사라진다.
	APDZombie* Thrower = Source.Get();
	APDCharacterBase* Victim = Cast<APDCharacterBase>(OtherActor);
	if (Thrower && Victim && Victim != Thrower && Victim->IsPlayerControlled() && Victim->IsAlive())
	{
		UPDAbilitySystemComponent* SourceASC = Thrower->GetPDAbilitySystemComponent();
		UPDAbilitySystemComponent* TargetASC = Victim->GetPDAbilitySystemComponent();
		const bool bApplied = SourceASC && TargetASC && UPDGE_Damage::ApplyDamage(*SourceASC, *TargetASC, Damage, Thrower, Penetration);
		UE_LOG(LogPDZombieProjectile, Verbose, TEXT("%s hit %s: damage %.0f %s"), *GetName(), *GetNameSafe(Victim), Damage,
			bApplied ? TEXT("applied") : TEXT("not applied"));
	}
	else
	{
		UE_LOG(LogPDZombieProjectile, Verbose, TEXT("%s stopped by %s"), *GetName(), *GetNameSafe(OtherActor));
	}
	Destroy();
}
