#include "PDZombieProjectile.h"

#include "PDZombie.h"
#include "PDZombieSubsystem.h"
#include "PADO/AI/Raider/PDRaiderTerritoryController.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "Components/CapsuleComponent.h"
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
		Movement->OnProjectileStop.AddUniqueDynamic(this, &ThisClass::HandleStop);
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

void APDZombieProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 좀비 캡슐에 걸어 둔 무시를 푼다(사라진 돌을 계속 무시 목록에 들고 있지 않게).
	for (const TWeakObjectPtr<UPrimitiveComponent>& Entry : IgnoringComponents)
	{
		if (UPrimitiveComponent* Component = Entry.Get()) Component->IgnoreComponentWhenMoving(Collision, false);
	}
	IgnoringComponents.Reset();
	Super::EndPlay(EndPlayReason);
}

void APDZombieProjectile::PostNetReceiveLocationAndRotation()
{
	// 기본 구현은 복제 위치를 바로 대입해 업데이트마다 튄다. 보간 대상이 붙은 클라이언트는 목표만 옮기고 외형이 따라오게 한다.
	if (!Movement || !Movement->bInterpMovement || !Movement->GetInterpolatedComponent())
	{
		Super::PostNetReceiveLocationAndRotation();
		return;
	}
	const FRepMovement& Replicated = GetReplicatedMovement();
	Movement->MoveInterpolationTarget(FRepMovement::RebaseOntoLocalOrigin(Replicated.Location, this), Replicated.Rotation);
}

void APDZombieProjectile::Launch(APDZombie& Thrower, const FVector& Velocity, const float InDamage, const float InPenetration)
{
	if (!HasAuthority()) return;
	Source = &Thrower;
	Damage = InDamage;
	Penetration = InPenetration;
	IgnoreZombie(Thrower);
	if (const UPDZombieSubsystem* Zombies = UPDZombieSubsystem::Get(this))
	{
		for (const TWeakObjectPtr<APDZombie>& Entry : Zombies->GetZombies())
		{
			if (APDZombie* Other = Entry.Get()) IgnoreZombie(*Other);
		}
	}
	Movement->Velocity = Velocity;
	Movement->UpdateComponentVelocity();
}

void APDZombieProjectile::IgnoreZombie(APDZombie& Zombie)
{
	Collision->IgnoreActorWhenMoving(&Zombie, true);
	UCapsuleComponent* Capsule = Zombie.GetCapsuleComponent();
	const TWeakObjectPtr<UPrimitiveComponent> Entry(Capsule);
	if (!Capsule || IgnoringComponents.Contains(Entry)) return;
	Capsule->IgnoreComponentWhenMoving(Collision, true);
	IgnoringComponents.Add(Entry);
}

void APDZombieProjectile::HandleStop(const FHitResult& ImpactResult)
{
	if (!HasAuthority() || bHitHandled) return;
	bHitHandled = true;
	UE_LOG(LogPDZombieProjectile, Verbose, TEXT("%s stopped by %s without a hit"), *GetName(), *GetNameSafe(ImpactResult.GetActor()));
	Destroy();
}

void APDZombieProjectile::HandleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	FVector NormalImpulse, const FHitResult& Hit)
{
	if (!HasAuthority() || bHitHandled) return;
	// 좀비는 맞지 않고 통과한다(던진 뒤 나온 좀비나 걸어 들어온 좀비도). 서로 무시하게 해 다음 이동부터 막지 않는다.
	// 돌이 그 좀비에 먼저 부딪혀 멈췄으면 HandleStop이 없앤다.
	if (APDZombie* Zombie = Cast<APDZombie>(OtherActor))
	{
		IgnoreZombie(*Zombie);
		return;
	}
	bHitHandled = true;
	// 활동 가능한 적대 대상에게 피해를 준다. 던진 좀비가 사라졌으면 피해 없이 사라진다.
	APDZombie* Thrower = Source.Get();
	APDCharacterBase* Victim = Cast<APDCharacterBase>(OtherActor);
	if (Thrower && Victim && Victim != Thrower && Victim->IsAlive() &&
		(Victim->IsPlayerControlled() || APDRaiderTerritoryController::IsRaiderPawn(Victim)))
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
