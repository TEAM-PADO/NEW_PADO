#include "Tutorial/PDBreakableActor.h"

#include "AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"

namespace PDBreakable
{
	/**
	 * 파괴 상태가 복제로 늦게 도착해도 연출을 재생하는 여유다. 이보다 오래 지난 파괴는
	 * 늦게 접속했거나 관련 범위에 새로 들어온 경우라 조각·효과 없이 깨진 모습만 맞춘다.
	 */
	constexpr double MaxReplicationDelay = 1.0;

	/** 엔진 기본 충돌 프리셋이다. 오브젝트 타입 Destructible, 모든 채널을 막는다(탄 채널 포함). */
	const FName IntactCollisionProfile(TEXT("Destructible"));

	/**
	 * 조각의 오브젝트 타입이다. 벽에 박혀 놓인 경우 그 벽이 이 타입만 무시하게 해 조각이 빠져나오게 한다.
	 * 총이 대상으로 보는 타입이지만 조각은 탄 채널을 무시하므로 맞지 않는다.
	 */
	constexpr ECollisionChannel FragmentObjectType = ECC_Destructible;

	/** 맞닿기만 한 바닥·벽까지 조각을 통과시키지 않도록, 깨지기 전 모습의 이만큼 안쪽과 겹치는 것만 찾는다. */
	constexpr float EmbeddedOverlapInset = 1.0f;
}

APDBreakableActor::APDBreakableActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetUpdateFrequency(10.0f);

	IntactMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("IntactMesh"));
	IntactMesh->SetCollisionProfileName(PDBreakable::IntactCollisionProfile);
	SetRootComponent(IntactMesh);

	BoundsBlocker = CreateDefaultSubobject<UBoxComponent>(TEXT("BoundsBlocker"));
	BoundsBlocker->SetupAttachment(IntactMesh);
	BoundsBlocker->SetCollisionProfileName(PDBreakable::IntactCollisionProfile);
	BoundsBlocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BoundsBlocker->SetHiddenInGame(true);
	BoundsBlocker->SetCanEverAffectNavigation(false);

	Fragments = CreateDefaultSubobject<UGeometryCollectionComponent>(TEXT("Fragments"));
	Fragments->SetupAttachment(IntactMesh);
	Fragments->SetHiddenInGame(true);
	Fragments->BodyInstance.bSimulatePhysics = false;
	Fragments->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// 조각은 바닥·벽과 다른 물체에만 부딪히고 탄·카메라·캐릭터는 막지 않는다.
	Fragments->SetCollisionObjectType(PDBreakable::FragmentObjectType);
	Fragments->SetCollisionResponseToAllChannels(ECR_Ignore);
	Fragments->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Fragments->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	Fragments->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	Fragments->SetCollisionResponseToChannel(PDBreakable::FragmentObjectType, ECR_Block);

	AbilitySystem = CreateDefaultSubobject<UPDAbilitySystemComponent>(TEXT("AbilitySystem"));
	AbilitySystem->SetIsReplicated(true);
	AbilitySystem->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);
	// 총알의 탄착 Cue(GCN_ImpactDefault)는 몸에 맞은 피 효과다. 맞은 대상의 ASC로 재생되므로 유리·나무 같은 물체에서는 막는다.
	AbilitySystem->bSuppressGameplayCues = true;
	HealthAttributes = CreateDefaultSubobject<UPDHealthAttributeSet>(TEXT("HealthAttributes"));
	CombatAttributes = CreateDefaultSubobject<UPDCombatAttributeSet>(TEXT("CombatAttributes"));
}

UAbilitySystemComponent* APDBreakableActor::GetAbilitySystemComponent() const
{
	return AbilitySystem;
}

void APDBreakableActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdateBoundsBlocker();
}

void APDBreakableActor::UpdateBoundsBlocker()
{
	if (!BoundsBlocker || !IntactMesh) return;
	if (!bBlockWholeBounds || BreakState.bBroken || !IntactMesh->GetStaticMesh())
	{
		BoundsBlocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return;
	}
	// 메시 로컬 경계 상자를 그대로 덮는다. 아주 얇은 면(유리)도 탄이 지나치지 않게 최소 두께를 둔다.
	const FBox Local = IntactMesh->GetStaticMesh()->GetBoundingBox();
	BoundsBlocker->SetRelativeLocation(Local.GetCenter());
	BoundsBlocker->SetBoxExtent(Local.GetExtent().ComponentMax(FVector(2.f)));
	BoundsBlocker->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
}

void APDBreakableActor::BeginPlay()
{
	Super::BeginPlay();
	UpdateBoundsBlocker();
	if (bBreakOnPawnImpact && HasAuthority())
	{
		GetWorldTimerManager().SetTimer(PawnImpactTimer, this, &ThisClass::CheckPawnImpact, 0.05f, true);
	}

	AbilitySystem->InitAbilityActorInfo(this, this);
	if (HasAuthority())
	{
		AbilitySystem->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), Durability);
		AbilitySystem->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), Durability);
		DamagedHandle = HealthAttributes->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
	}

	// 복제가 BeginPlay보다 먼저 도착했으면 여기서 반영한다.
	ApplyBreakState();
}

void APDBreakableActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HealthAttributes)
	{
		HealthAttributes->OnDamaged.Remove(DamagedHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void APDBreakableActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(APDBreakableActor, BreakState);
}

FVector APDBreakableActor::GetBreakableCenter() const
{
	return IntactMesh ? FVector(IntactMesh->Bounds.Origin) : GetActorLocation();
}

void APDBreakableActor::HandleDamaged(const FPDDamageEvent& Event)
{
	// 내구도가 0이 되는 피해 한 번만 처리한다. 같은 틱에 남은 펠릿은 무시된다.
	if (!HasAuthority() || BreakState.bBroken || !Event.DepletedHealth())
	{
		return;
	}

	// 총·근접 피해에는 맞은 곳이 실려 온다. 폭발 피해에는 없으므로 중심에서 사방으로 흩어진다.
	FVector Point = GetBreakableCenter();
	FVector Direction = FVector::ZeroVector;
	const FHitResult* Hit = Event.EffectSpec.GetEffectContext().GetHitResult();
	if (Hit && Hit->GetActor() == this)
	{
		Point = Hit->ImpactPoint;
		Direction = (Hit->TraceEnd - Hit->TraceStart).GetSafeNormal();
		if (Direction.IsNearlyZero())
		{
			Direction = -Hit->ImpactNormal;
		}
	}

	BreakAt(Point, Direction);
}

void APDBreakableActor::BreakAt(const FVector& Point, const FVector& Direction)
{
	if (!HasAuthority() || BreakState.bBroken) return;
	BreakState.bBroken = true;
	BreakState.BreakPoint = Point;
	BreakState.BreakDirection = Direction;
	BreakState.BrokenServerTime = GetServerTime();
	ForceNetUpdate();

	// 서버(호스트)는 OnRep이 불리지 않으므로 직접 반영한다.
	ApplyBreakState();
}

void APDBreakableActor::NotifyHit(UPrimitiveComponent* MyComp, AActor* Other, UPrimitiveComponent* OtherComp, const bool bSelfMoved,
	const FVector HitLocation, const FVector HitNormal, const FVector NormalImpulse, const FHitResult& Hit)
{
	Super::NotifyHit(MyComp, Other, OtherComp, bSelfMoved, HitLocation, HitNormal, NormalImpulse, Hit);
	// 캐릭터 이동 스윕이 막히면 엔진이 부딪힌 쪽(이 물체)에도 알린다. 그 속도가 빠르면 몸으로 깬다.
	const APawn* Pawn = Cast<APawn>(Other);
	if (!bBreakOnPawnImpact || !HasAuthority() || BreakState.bBroken || !Pawn) return;
	const FVector Velocity = Pawn->GetVelocity();
	UE_LOG(LogTemp, Log, TEXT("PD.Breakable: %s hit by %s at %.0f cm/s (need %.0f)."), *GetName(), *Pawn->GetName(), Velocity.Size2D(), PawnImpactSpeed);
	if (Velocity.Size2D() < PawnImpactSpeed) return;
	BreakAt(HitLocation, Velocity.GetSafeNormal2D());
}

void APDBreakableActor::CheckPawnImpact()
{
	if (!bBreakOnPawnImpact || BreakState.bBroken || !BoundsBlocker || !HasAuthority())
	{
		GetWorldTimerManager().ClearTimer(PawnImpactTimer);
		return;
	}
	// 막는 상자를 캐릭터 캡슐 반지름 + 여유만큼 키운 범위 안에서, 상자 쪽으로 빠르게 움직이는 캐릭터가 있으면 깬다.
	const FBox Box = BoundsBlocker->Bounds.GetBox().ExpandBy(FVector(60.f, 60.f, 20.f));
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APawn* Pawn = It->IsValid() ? (*It)->GetPawn() : nullptr;
		if (!Pawn || !Box.IsInside(Pawn->GetActorLocation())) continue;
		const FVector Velocity = Pawn->GetVelocity();
		const FVector ToBox = BoundsBlocker->Bounds.Origin - Pawn->GetActorLocation();
		const float TowardSpeed = FVector::DotProduct(Velocity.GetSafeNormal2D() * Velocity.Size2D(), ToBox.GetSafeNormal2D());
		if (Velocity.Size2D() >= PawnImpactSpeed && TowardSpeed > 0.f)
		{
			UE_LOG(LogTemp, Log, TEXT("PD.Breakable: %s broken by %s running at %.0f cm/s."), *GetName(), *Pawn->GetName(), Velocity.Size2D());
			BreakAt(Pawn->GetActorLocation(), Velocity.GetSafeNormal2D());
			return;
		}
	}
}

void APDBreakableActor::OnRep_BreakState()
{
	if (HasActorBegunPlay())
	{
		ApplyBreakState();
	}
}

void APDBreakableActor::ApplyBreakState()
{
	if (!BreakState.bBroken || bBreakApplied)
	{
		return;
	}
	bBreakApplied = true;

	// 깨지기 전 모습은 숨기고, 더는 공격을 받지도 길을 막지도 않는다.
	IntactMesh->SetHiddenInGame(true);
	IntactMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (BoundsBlocker) BoundsBlocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 데디케이티드 서버는 보여 줄 화면이 없다. 늦게 받은 쪽은 이미 끝난 파괴를 다시 재생하지 않는다.
	const double Now = GetServerTime();
	if (GetNetMode() == NM_DedicatedServer || Now < 0.0 ||
		Now - BreakState.BrokenServerTime > PDBreakable::MaxReplicationDelay)
	{
		return;
	}

	if (Fragments && Fragments->GetRestCollection())
	{
		LetFragmentsLeaveEmbeddedGeometry();
		Fragments->SetHiddenInGame(false);
		Fragments->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Fragments->SetSimulatePhysics(true);
		GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::LaunchFragments);
	}

	const FVector Point = BreakState.BreakPoint;
	const FVector Direction = BreakState.BreakDirection;
	if (BreakEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			this,
			BreakEffect,
			Point,
			Direction.IsNearlyZero() ? GetActorRotation() : Direction.Rotation());
	}
	if (BreakSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, BreakSound, Point);
	}
}

void APDBreakableActor::LetFragmentsLeaveEmbeddedGeometry()
{
	UWorld* World = GetWorld();
	const FBox LocalBox = IntactMesh ? IntactMesh->CalcLocalBounds().GetBox() : FBox(ForceInit);
	if (!World || !LocalBox.IsValid)
	{
		return;
	}

	// 깨지기 전 모습과 겹치는 스태틱 물체(박혀 있는 벽·기둥)가 조각 타입을 무시하게 한다.
	// 조각이 그 안에서 시작해도 끼이지 않고 빠져나와 떨어진다. 게임 중에만 바뀌고 맵에는 저장되지 않는다.
	// 바닥에 박혀 있으면 조각이 그 바닥도 통과하므로 바닥과는 겹치지 않게 놓는다.
	const FTransform& MeshTransform = IntactMesh->GetComponentTransform();
	const FVector HalfExtent = (LocalBox.GetExtent() * MeshTransform.GetScale3D().GetAbs()
		- FVector(PDBreakable::EmbeddedOverlapInset)).ComponentMax(FVector(UE_KINDA_SMALL_NUMBER));
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDBreakableEmbedded), false, this);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(
		Overlaps,
		MeshTransform.TransformPosition(LocalBox.GetCenter()),
		MeshTransform.GetRotation(),
		FCollisionObjectQueryParams(ECC_WorldStatic),
		FCollisionShape::MakeBox(HalfExtent),
		Params);

	for (const FOverlapResult& Overlap : Overlaps)
	{
		if (UPrimitiveComponent* Component = Overlap.GetComponent())
		{
			Component->SetCollisionResponseToChannel(PDBreakable::FragmentObjectType, ECR_Ignore);
		}
	}
}

void APDBreakableActor::LaunchFragments()
{
	if (!Fragments)
	{
		return;
	}

	Fragments->CrumbleActiveClusters();
	if (BreakImpulseStrength <= 0.0f || BreakImpulseRadius <= 0.0f)
	{
		return;
	}

	// 맞은 곳에서 공격자 쪽으로 물린 점을 중심으로 밀어, 조각이 공격 방향으로 흩어지게 한다.
	const FVector Direction = BreakState.BreakDirection;
	const FVector Origin = FVector(BreakState.BreakPoint) - Direction * BreakImpulseOffset;
	Fragments->AddRadialImpulse(Origin, BreakImpulseRadius, BreakImpulseStrength, RIF_Linear, true);
}

double APDBreakableActor::GetServerTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return -1.0;
	}
	if (const AGameStateBase* GameState = World->GetGameState())
	{
		return GameState->GetServerWorldTimeSeconds();
	}
	// GameState가 아직 없으면 서버만 자기 시각을 쓴다. 클라이언트는 비교할 기준이 없어 연출 없이 맞춘다.
	return HasAuthority() ? World->GetTimeSeconds() : -1.0;
}
