#include "PDOctoRock.h"

#include "PDOcto.h"
#include "PDOctoAttackComponent.h"
#include "PDOctoConfigData.h"
#include "PDOctoFX.h"
#include "AI/Zombie/PDZombie.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "Particles/ParticleSystemComponent.h"
#include "TimerManager.h"

namespace PDOctoRockRules
{
	/** 상태 시작 뒤 이 시간이 지나 받은 참가자에게는 그 순간의 FX를 띄우지 않는다. */
	constexpr float LateFXSeconds = 0.3f;
	/** 꽂힌 돌을 놓을 바닥을 찾는 깊이. */
	constexpr float RestSearchDepth = 600.0f;
	/** 사라진 뒤 복제가 끝날 때까지 남겨 두는 시간. */
	constexpr float GoneLifeSeconds = 1.0f;
}

APDOctoRock::APDOctoRock()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	// 위치는 복제된 상태로 각 기기가 맞춘다(솟음·비행은 시작 서버 시각 기준).
	SetReplicateMovement(false);
	SetCanBeDamaged(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	// 기본: 일반 메시 충돌로 모든 채널을 막는다(Pawn·총알 Weapon 포함). 카메라는 통과. BP에서 바꿀 수 있다.
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Mesh->SetCollisionObjectType(ECC_WorldDynamic);
	Mesh->SetCollisionResponseToAllChannels(ECR_Block);
	Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
}

APDOcto* APDOctoRock::GetOcto() const
{
	return Cast<APDOcto>(GetOwner());
}

const UPDOctoConfigData& APDOctoRock::GetConfig() const
{
	const APDOcto* Octo = GetOcto();
	return Octo ? Octo->GetConfig() : *GetDefault<UPDOctoConfigData>();
}

float APDOctoRock::GetServerTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? static_cast<float>(GameState->GetServerWorldTimeSeconds()) : (World ? World->GetTimeSeconds() : 0.0f);
}

float APDOctoRock::GetPhaseElapsed() const
{
	return FMath::Max(0.0f, GetServerTime() - State.PhaseStartServerTime);
}

// ---------------------------------------------------------------------------
// 서버

void APDOctoRock::BeginRising(const FVector& GroundLocation, const float RiseSeconds)
{
	if (!HasAuthority()) return;
	SetState(EPDOctoRockPhase::Rising, GroundLocation, GetActorForwardVector());
	GetWorldTimerManager().SetTimer(PhaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (State.Phase == EPDOctoRockPhase::Rising) SetState(EPDOctoRockPhase::Ground, State.Location, State.Direction);
	}), FMath::Max(RiseSeconds, 0.01f), false);
}

void APDOctoRock::Hold()
{
	if (!HasAuthority() || !IsOnGround()) return;
	GetWorldTimerManager().ClearTimer(PhaseTimer);
	SetState(EPDOctoRockPhase::Held, State.Location, State.Direction);
}

void APDOctoRock::Launch(const FVector& Goal, const TArray<AActor*>& IgnoredActors)
{
	if (!HasAuthority() || IsGone() || State.Phase == EPDOctoRockPhase::Flying || State.Phase == EPDOctoRockPhase::Embedded) return;
	GetWorldTimerManager().ClearTimer(PhaseTimer);
	// 손(또는 바닥)의 지금 돌 위치에서 고정 지점에 닿는 포물선. 든 돌은 손 쪽으로 당겨져 있어 루트 대신 메시 위치를 쓴다.
	const FVector Start = Mesh->GetComponentLocation() - GetActorQuat().RotateVector(MeshBaseLocation);
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	const UPDOctoConfigData& Config = GetConfig();
	State.Velocity = ComputeLaunchVelocity(Start, Goal, Config.RockArcHeight, Config.RockGravity);
	FVector Direction = FVector(State.Velocity).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) Direction = GetOcto() ? GetOcto()->GetActorForwardVector() : FVector::ForwardVector;
	FlightIgnored.Reset();
	for (AActor* Actor : IgnoredActors) FlightIgnored.Add(Actor);
	SetState(EPDOctoRockPhase::Flying, Start, Direction);
}

float APDOctoRock::ComputeFlightTime(const FVector& Start, const FVector& Goal, const float ArcHeight, const float Gravity)
{
	// 꼭대기까지 올라가는 시간 + 꼭대기에서 고정 지점 높이까지 내려오는 시간.
	const float G = FMath::Max(Gravity, 1.0f);
	const float ApexZ = FMath::Max(Start.Z, Goal.Z) + FMath::Max(ArcHeight, 0.0f);
	const float Rise = FMath::Max(ApexZ - Start.Z, 0.0f);
	const float Fall = FMath::Max(ApexZ - Goal.Z, 0.0f);
	return FMath::Max(FMath::Sqrt(2.0f * Rise / G) + FMath::Sqrt(2.0f * Fall / G), 0.05f);
}

FVector APDOctoRock::ComputeLaunchVelocity(const FVector& Start, const FVector& Goal, const float ArcHeight, const float Gravity)
{
	// 비행 시간(ComputeFlightTime) 동안 수평 거리를 간다. 세로 출발 속도는 꼭대기까지 오르는 속도.
	const float G = FMath::Max(Gravity, 1.0f);
	const float ApexZ = FMath::Max(Start.Z, Goal.Z) + FMath::Max(ArcHeight, 0.0f);
	const float VerticalSpeed = FMath::Sqrt(2.0f * G * FMath::Max(ApexZ - Start.Z, 0.0f));
	const float FlightTime = ComputeFlightTime(Start, Goal, ArcHeight, Gravity);
	const FVector Horizontal = FVector(Goal.X - Start.X, Goal.Y - Start.Y, 0.0f) / FlightTime;
	return FVector(Horizontal.X, Horizontal.Y, VerticalSpeed);
}

FVector APDOctoRock::GetArcPoint(const FVector& Start, const FVector& Velocity, const float Gravity, const float Time)
{
	return Start + Velocity * Time - FVector(0.0f, 0.0f, 0.5f * Gravity * Time * Time);
}

void APDOctoRock::Despawn()
{
	if (!HasAuthority() || IsGone()) return;
	GetWorldTimerManager().ClearTimer(PhaseTimer);
	SetState(EPDOctoRockPhase::Gone, GetActorLocation(), State.Direction);
	// 참가자가 사라짐 상태(FX)를 받을 시간을 두고 제거한다.
	SetLifeSpan(PDOctoRockRules::GoneLifeSeconds);
}

void APDOctoRock::UpdateFlightServer(const float DeltaSeconds)
{
	const UPDOctoConfigData& Config = GetConfig();
	const float Elapsed = GetPhaseElapsed();
	const FVector Current = GetActorLocation();
	const FVector Next = GetArcPoint(State.Location, State.Velocity, Config.RockGravity, Elapsed);
	FHitResult Hit;
	if (SweepFlight(Current, Next, Hit))
	{
		SetActorLocation(Hit.Location);
		Embed(Hit.Location);
		return;
	}
	SetActorLocation(Next);
	if (Elapsed >= Config.RockMaxFlightSeconds) Embed(Next);
}

bool APDOctoRock::SweepFlight(const FVector& From, const FVector& To, FHitResult& OutHit) const
{
	// 돌 반경 구로 채널 검사(돌의 오브젝트 유형 기준 응답): 월드·Pawn·꽂힌 돌은 막고, 겹침 전용 Trigger는 막지 않는다.
	// 출발 순간 이미 겹친 것(손 높이가 낮아 바닥에 닿아 있는 경우 등)은 막힘으로 보지 않는다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDOctoRockFlight), false, this);
	Params.bFindInitialOverlaps = false;
	if (AActor* Octo = GetOwner()) Params.AddIgnoredActor(Octo);
	for (const TWeakObjectPtr<AActor>& Ignored : FlightIgnored)
	{
		if (AActor* Actor = Ignored.Get()) Params.AddIgnoredActor(Actor);
	}
	// 좀비(천장 낙하 등)는 통과한다. 좀비에 꽂혀 공중에 멈추지 않게. 래그돌 중인 몸도 같은 액터라 함께 무시된다.
	for (TActorIterator<APDZombie> It(GetWorld()); It; ++It) Params.AddIgnoredActor(*It);
	return GetWorld()->SweepSingleByChannel(OutHit, From, To, FQuat::Identity, ECC_WorldDynamic,
		FCollisionShape::MakeSphere(GetConfig().RockRadius), Params);
}

void APDOctoRock::Embed(const FVector& Impact)
{
	// 꽂힌 돌은 막힌 지점 아래 바닥에 놓는다(플레이어·벽에 막혀도 공중에 뜨지 않게). 범위 피해 중심도 그 바닥이다.
	FVector Rest = Impact;
	FHitResult Ground;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDOctoRockRest), false, this);
	if (AActor* Octo = GetOwner()) Params.AddIgnoredActor(Octo);
	// 바닥(정적 지형)만 찾는다. 플레이어·다른 돌 위에 놓지 않는다.
	if (GetWorld()->LineTraceSingleByObjectType(Ground, Impact, Impact - FVector(0.0f, 0.0f, PDOctoRockRules::RestSearchDepth),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		Rest = Ground.ImpactPoint;
	}
	// 피해를 먼저 주고, 맞은 플레이어를 상태에 담아 복제한다(각 기기가 그 몸에 적중 FX를 띄운다).
	TArray<AActor*> HitActors;
	if (APDOcto* Octo = GetOcto())
	{
		if (UPDOctoAttackComponent* Attack = Octo->GetAttack()) Attack->HandleRockImpact(*this, Rest, &HitActors);
	}
	State.HitActors.Reset();
	for (AActor* Hit : HitActors) State.HitActors.Add(Hit);
	SetState(EPDOctoRockPhase::Embedded, Rest, State.Direction);
	GetWorldTimerManager().SetTimer(PhaseTimer, this, &ThisClass::Despawn, FMath::Max(GetConfig().RockEmbedSeconds, 0.01f), false);
}

// ---------------------------------------------------------------------------
// 상태 적용 (모든 기기)

void APDOctoRock::SetState(const EPDOctoRockPhase Phase, const FVector& Location, const FVector& Direction)
{
	const FPDOctoRockState Previous = State;
	State.Phase = Phase;
	State.Location = Location;
	State.Direction = Direction.GetSafeNormal();
	State.PhaseStartServerTime = GetServerTime();
	ApplyState(Previous);
	ForceNetUpdate();
}

void APDOctoRock::OnRep_State(const FPDOctoRockState& PreviousState)
{
	ApplyState(PreviousState);
}

void APDOctoRock::ApplyState(const FPDOctoRockState& PreviousState)
{
	if (State.Phase == PreviousState.Phase) return;
	const UPDOctoConfigData& Config = GetConfig();
	const bool bFresh = GetPhaseElapsed() < PDOctoRockRules::LateFXSeconds;
	const FRotator Facing(0.0f, FVector(State.Direction).Rotation().Yaw, 0.0f);
	// 바닥에서 집는 순간의 메시 위치(손으로 끌려오는 연출의 시작점). 늦게 받아 바닥 모습이 없었으면 끌려오지 않는다.
	if (State.Phase == EPDOctoRockPhase::Held && (PreviousState.Phase == EPDOctoRockPhase::Rising || PreviousState.Phase == EPDOctoRockPhase::Ground))
	{
		HeldFrom = Mesh->GetComponentTransform();
	}
	else
	{
		HeldFrom.Reset();
	}
	SetActorTickEnabled(false);
	Mesh->SetRelativeLocationAndRotation(MeshBaseLocation, MeshBaseRotation);

	switch (State.Phase)
	{
	case EPDOctoRockPhase::Rising:
	case EPDOctoRockPhase::Ground:
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		SetActorLocation(State.Location);
		SetActorHiddenInGame(false);
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		if (State.Phase == EPDOctoRockPhase::Rising)
		{
			if (bFresh)
			{
				PDOctoFX::SpawnAtLocation(this, Config.RockRiseFX.System, State.Location, Facing, Config.RockRiseFX.Scale);
				PDOctoFX::PlaySounds(this, Config.RockRiseSounds, State.Location, Config.SoundAttenuation, Config.SoundClass);
			}
			// 솟는 동안 메시만 바닥 아래에서 올린다(Tick).
			SetActorTickEnabled(true);
			Tick(0.0f);
		}
		if (!IdleFX.IsValid()) IdleFX = PDOctoFX::SpawnAttached(Config.RockIdleFX.System, Root, NAME_None, Config.RockIdleFX.Scale);
		return;
	case EPDOctoRockPhase::Held:
	{
		StopAttachedFX();
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		APDOcto* Octo = GetOcto();
		USkeletalMeshComponent* OctoMesh = Octo ? Octo->GetMesh() : nullptr;
		if (OctoMesh && OctoMesh->DoesSocketExist(Config.RockHandSocket))
		{
			AttachToComponent(OctoMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Config.RockHandSocket);
		}
		else if (Octo)
		{
			// 소켓이 없으면 옥토 정면 캡슐 위쪽에 든다.
			const UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
			SetActorLocation(Octo->GetActorLocation() + Octo->GetActorForwardVector() * Capsule->GetScaledCapsuleRadius()
				+ FVector(0.0f, 0.0f, Capsule->GetScaledCapsuleHalfHeight()));
			AttachToActor(Octo, FAttachmentTransformRules::KeepWorldTransform);
		}
		// 메시는 바닥 자리에서 손으로 끌려온 뒤 손을 따른다(Tick).
		SetActorTickEnabled(true);
		UpdateHeldMesh();
		return;
	}
	case EPDOctoRockPhase::Flying:
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		SetActorLocation(State.Location);
		SetActorRotation(FVector(State.Direction).Rotation());
		SetActorHiddenInGame(false);
		// 날아가는 돌도 총알을 막는다. 충돌 판정은 서버의 구 검사가 하고, 메시는 막는 용도다.
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		if (bFresh)
		{
			PDOctoFX::SpawnAtLocation(this, Config.RockThrowFX.System, State.Location, Facing, Config.RockThrowFX.Scale);
			PDOctoFX::PlaySounds(this, Config.RockThrowSounds, State.Location, Config.SoundAttenuation, Config.SoundClass);
		}
		TrailFX = PDOctoFX::SpawnAttached(Config.RockTrailFX.System, Root, NAME_None, Config.RockTrailFX.Scale);
		// 메시만 무작위 축으로 돈다(기기마다 다른 축, 복제 없음). 꽂히면 메시 자세를 되돌린다.
		SpinAxis = FMath::VRand();
		SetActorTickEnabled(true);
		return;
	case EPDOctoRockPhase::Embedded:
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		StopAttachedFX();
		SetActorLocation(State.Location);
		SetActorHiddenInGame(false);
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		if (bFresh)
		{
			PDOctoFX::SpawnAtLocation(this, Config.RockImpactFX.System, State.Location, Facing, Config.RockImpactFX.Scale);
			PDOctoFX::PlayCameraShake(this, Config.RockImpactShake, State.Location);
			PDOctoFX::PlaySounds(this, Config.RockImpactSounds, State.Location, Config.SoundAttenuation, Config.SoundClass);
			// 맞은 플레이어마다 그 몸 위치에 적중 FX(돌이 날아온 방향을 본다).
			for (const AActor* Hit : State.HitActors)
			{
				if (IsValid(Hit)) PDOctoFX::SpawnAtLocation(this, Config.RockHitCharacterFX.System, Hit->GetActorLocation(), Facing, Config.RockHitCharacterFX.Scale);
			}
		}
		return;
	case EPDOctoRockPhase::Gone:
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		StopAttachedFX();
		if (bFresh && PreviousState.Phase != EPDOctoRockPhase::None)
		{
			PDOctoFX::SpawnAtLocation(this, Config.RockDespawnFX.System, GetActorLocation(), Facing, Config.RockDespawnFX.Scale);
		}
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SetActorHiddenInGame(true);
		return;
	default:
		return;
	}
}

void APDOctoRock::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (State.Phase == EPDOctoRockPhase::Rising)
	{
		const UPDOctoConfigData& Config = GetConfig();
		const float Alpha = FMath::Clamp(GetPhaseElapsed() / FMath::Max(Config.RockRiseSeconds, 0.01f), 0.0f, 1.0f);
		Mesh->SetRelativeLocation(MeshBaseLocation - FVector(0.0f, 0.0f, Config.RockRiseDepth * (1.0f - Alpha)));
		if (Alpha >= 1.0f) SetActorTickEnabled(false);
		return;
	}
	if (State.Phase == EPDOctoRockPhase::Held)
	{
		UpdateHeldMesh();
		return;
	}
	if (State.Phase != EPDOctoRockPhase::Flying) return;
	// 외형 회전(연출). 데디케이티드 서버는 그리지 않으므로 돌리지 않는다.
	if (GetNetMode() != NM_DedicatedServer && GetConfig().RockSpinDegreesPerSecond > 0.0f)
	{
		Mesh->AddLocalRotation(FQuat(SpinAxis, FMath::DegreesToRadians(GetConfig().RockSpinDegreesPerSecond * DeltaSeconds)));
	}
	if (HasAuthority())
	{
		UpdateFlightServer(DeltaSeconds);
		return;
	}
	// 참가자: 출발 위치·방향·시작 서버 시각으로 같은 포물선 위치를 맞춘다(꽂힘은 서버 상태로 받는다).
	const UPDOctoConfigData& Config = GetConfig();
	const float Elapsed = FMath::Min(GetPhaseElapsed(), Config.RockMaxFlightSeconds);
	SetActorLocation(GetArcPoint(State.Location, State.Velocity, Config.RockGravity, Elapsed));
}

void APDOctoRock::UpdateHeldMesh()
{
	const UPDOctoConfigData& Config = GetConfig();
	// 손 소켓은 원본 크기 돌의 중심이다. 작게 쓴 돌은 소켓에서 손 쪽으로 (1 - 크기 비율)만큼 당겨 손바닥에 붙인다.
	FVector Offset = MeshBaseLocation;
	const APDOcto* Octo = GetOcto();
	const USkeletalMeshComponent* OctoMesh = Octo ? Octo->GetMesh() : nullptr;
	const float MeshScale = Mesh->GetRelativeScale3D().GetAbsMax();
	if (OctoMesh && GetAttachParentSocketName() == Config.RockHandSocket && MeshScale < 1.0f
		&& OctoMesh->GetBoneIndex(Config.RockGripBone) != INDEX_NONE)
	{
		const FVector GripLocal = Root->GetComponentTransform().InverseTransformPosition(OctoMesh->GetBoneLocation(Config.RockGripBone));
		Offset += GripLocal * (1.0f - MeshScale);
	}
	const float Blend = HeldFrom.IsSet() && Config.RockGrabBlendSeconds > KINDA_SMALL_NUMBER
		? FMath::Clamp(GetPhaseElapsed() / Config.RockGrabBlendSeconds, 0.0f, 1.0f) : 1.0f;
	if (Blend >= 1.0f)
	{
		HeldFrom.Reset();
		Mesh->SetRelativeLocationAndRotation(Offset, MeshBaseRotation);
		return;
	}
	// 바닥 자리에서 손까지 끌려온다(처음엔 빠르게, 손 가까이서 느리게).
	const FTransform Goal = FTransform(MeshBaseRotation, Offset) * Root->GetComponentTransform();
	const float Alpha = FMath::InterpEaseOut(0.0f, 1.0f, Blend, 2.0f);
	Mesh->SetWorldLocationAndRotation(FMath::Lerp(HeldFrom->GetLocation(), Goal.GetLocation(), Alpha),
		FQuat::Slerp(HeldFrom->GetRotation(), Goal.GetRotation(), Alpha));
}

void APDOctoRock::StopAttachedFX()
{
	if (UFXSystemComponent* FX = IdleFX.Get()) FX->Deactivate();
	if (UFXSystemComponent* FX = TrailFX.Get()) FX->Deactivate();
	IdleFX.Reset();
	TrailFX.Reset();
}

void APDOctoRock::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	// BP에서 정한 메시 위치(돌 바닥을 루트에 맞추는 오프셋). 복제 상태를 받기 전에 잡는다. 솟는 연출은 이 위치 기준으로 아래에서 올린다.
	MeshBaseLocation = Mesh->GetRelativeLocation();
	MeshBaseRotation = Mesh->GetRelativeRotation();
}

void APDOctoRock::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(PhaseTimer);
	StopAttachedFX();
	Super::EndPlay(EndPlayReason);
}

void APDOctoRock::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, State);
}
