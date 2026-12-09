#include "PDHunterTrap.h"

#include "PDHunter.h"
#include "PDHunterCombatComponent.h"
#include "PDHunterTrapComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "PADO/AbilitySystem/Attribute/PDCombatAttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_MoveSpeedMultiplier.h"
#include "PADO/AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundAttenuation.h"

namespace
{
	TAutoConsoleVariable<int32> CVarHunterTrapLandingDebug(TEXT("PD.Hunter.TrapLandingDebug"), 0,
		TEXT("1: 실제 착지에 실패한 덫마다 사유를 한 번 기록하고 충돌 지점을 2초 그린다. 투척 예측은 기록하지 않는다."));

	/** Foliage 모듈 의존 없이 칠한 Foliage 인스턴스를 구분한다. 찾을 때까지만 다시 조회한다. */
	bool IsFoliageInstanceComponent(const UPrimitiveComponent& Component)
	{
		static const UClass* FoliageClass = nullptr;
		if (!FoliageClass) FoliageClass = FindObject<UClass>(nullptr, TEXT("/Script/Foliage.FoliageInstancedStaticMeshComponent"));
		return FoliageClass && Component.IsA(FoliageClass);
	}
}

UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_PD_State_Rooted, "State.Rooted", "사냥꾼 덫에 속박됨. 점프·Traversal 차단 연결용");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_PD_State_RootProtected, "State.RootProtected", "덫 속박 해제 후 재속박 보호");

UPDGE_HunterTrapProtection::UPDGE_HunterTrapProtection()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(3.0f));
}

APDHunterTrap::APDHunterTrap()
{
	bReplicates = true;
	SetReplicateMovement(true);

	// 비행 중 바닥·벽에 막히고 총격 추적에 맞는다. 플레이어(Pawn) 이동·카메라·시야 추적은 막지 않는다.
	Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	Body->InitBoxExtent(FVector(25.0f, 25.0f, 5.0f));
	Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Body->SetCollisionObjectType(ECC_Pawn);
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Body->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	Body->SetCollisionResponseToChannel(PDCollisionChannel::Weapon, ECR_Block);
	Body->SetGenerateOverlapEvents(false);
	Body->SetCanEverAffectNavigation(false);
	RootComponent = Body;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Body);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded()) Mesh->SetStaticMesh(Cube.Object);
	Mesh->SetRelativeScale3D(FVector(0.5f, 0.5f, 0.1f));
	// 사냥꾼 BP 중 C++ 덫을 그대로 쓰는 쪽(BP_PDHunter)도 같은 소리를 내도록 기본값으로 둔다. BP_PDHunterTrap은 자체 값을 쓴다.
	static ConstructorHelpers::FObjectFinder<USoundWave> CatchAudio(
		TEXT("/Game/PADO/Audio/Hunter/SW_HunterTrap_Catch.SW_HunterTrap_Catch"));
	CatchSound = CatchAudio.Object;
	static ConstructorHelpers::FObjectFinder<USoundWave> LandAudio(
		TEXT("/Game/PADO/Audio/Hunter/SW_HunterTrap_Land.SW_HunterTrap_Land"));
	LandSound = LandAudio.Object;
	static ConstructorHelpers::FObjectFinder<USoundWave> BreakAudio(
		TEXT("/Game/PADO/Audio/Hunter/SW_HunterTrap_Break.SW_HunterTrap_Break"));
	BreakSound = BreakAudio.Object;

	Trigger = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	Trigger->SetupAttachment(Body);
	Trigger->InitSphereRadius(50.0f);
	Trigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Trigger->SetCollisionObjectType(ECC_WorldDynamic);
	Trigger->SetCollisionResponseToAllChannels(ECR_Ignore);
	Trigger->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	Trigger->SetGenerateOverlapEvents(false);
	Trigger->SetCanEverAffectNavigation(false);

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->bAutoActivate = false;
	Movement->bShouldBounce = false;
	Movement->InitialSpeed = 0.0f;
	Movement->MaxSpeed = 0.0f;

	AbilitySystem = CreateDefaultSubobject<UPDAbilitySystemComponent>(TEXT("AbilitySystem"));
	AbilitySystem->SetIsReplicated(true);
	AbilitySystem->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);
	HealthAttributes = CreateDefaultSubobject<UPDHealthAttributeSet>(TEXT("HealthAttributes"));
	CombatAttributes = CreateDefaultSubobject<UPDCombatAttributeSet>(TEXT("CombatAttributes"));
}

UAbilitySystemComponent* APDHunterTrap::GetAbilitySystemComponent() const
{
	return AbilitySystem;
}

void APDHunterTrap::BeginPlay()
{
	Super::BeginPlay();
	AbilitySystem->InitAbilityActorInfo(this, this);
	if (!HasAuthority()) return;
	AbilitySystem->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), MaxHealth);
	AbilitySystem->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), MaxHealth);
	DamagedHandle = HealthAttributes->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
	Movement->OnProjectileStop.AddDynamic(this, &ThisClass::HandleProjectileStop);
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &ThisClass::HandleTriggerOverlap);
}

void APDHunterTrap::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(StateTimer);
	// 파괴·발동 종료·전체 정리 모두 이 경로로 속박을 푼다. 레벨 종료에는 보호를 주지 않는다.
	if (HasAuthority()) ReleaseCapture(EndPlayReason == EEndPlayReason::Destroyed);
	HealthAttributes->OnDamaged.Remove(DamagedHandle);
	Super::EndPlay(EndPlayReason);
}

void APDHunterTrap::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDHunterTrap, State);
	DOREPLIFETIME(APDHunterTrap, StateServerTime);
	DOREPLIFETIME(APDHunterTrap, CapturedPlayer);
}

void APDHunterTrap::Launch(const FVector& Velocity)
{
	// 던진 사냥꾼과 든 무기에 손에서 바로 막히지 않게 한다.
	TArray<AActor*> Ignored;
	GetThrowerIgnoredActors(GetOwner(), Ignored);
	for (AActor* Actor : Ignored) Body->IgnoreActorWhenMoving(Actor, true);
	Movement->Velocity = Velocity;
	Movement->Activate(true);
	SetState(EPDHunterTrapState::Flying);
	GetWorldTimerManager().SetTimer(StateTimer, this, &ThisClass::Expire, MaxFlightSeconds);
}

void APDHunterTrap::SetState(const EPDHunterTrapState NewState)
{
	State = NewState;
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	StateServerTime = GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	ForceNetUpdate();
	BP_TrapStateChanged(State);
	if (State == EPDHunterTrapState::Arming) PlayTrapSound(LandSound, GetActorLocation());
}

void APDHunterTrap::OnRep_State()
{
	// 처음 받은 비행 상태는 기본값과 같아 알림이 없다. 비행 연출은 BP의 BeginPlay에서 시작한다.
	BP_TrapStateChanged(State);
	// 착지 소리는 상태 복제로 각 클라이언트가 낸다. 늦게 들어와 이미 활성화된 덫을 받으면 Armed라 울리지 않는다.
	if (State == EPDHunterTrapState::Arming) PlayTrapSound(LandSound, GetActorLocation());
}

void APDHunterTrap::GetThrowerIgnoredActors(const AActor* Thrower, TArray<AActor*>& OutActors)
{
	OutActors.Reset();
	if (!Thrower) return;
	Thrower->GetAttachedActors(OutActors, true, true);
	OutActors.Add(const_cast<AActor*>(Thrower));
}

bool APDHunterTrap::IsPlaceableSurface(const FHitResult& Hit) const
{
	const UPrimitiveComponent* Component = Hit.GetComponent();
	if (!Component) return false;
	const AActor* Actor = Hit.GetActor();
	auto HasTag = [Component, Actor](const FName Tag)
	{
		return !Tag.IsNone() && (Component->ComponentHasTag(Tag) || (Actor && Actor->ActorHasTag(Tag)));
	};
	// 태그 → 컴포넌트 종류 → 메시 경로 → 물리 표면 순서로 저렴한 것부터 본다. 이름 문자열은 보지 않는다.
	if (HasTag(NonPlaceableSurfaceTag)) return false;
	if (HasTag(PlaceableSurfaceTag)) return true;
	if (bRejectFoliageInstances && IsFoliageInstanceComponent(*Component)) return false;
	if (!NonPlaceableMeshes.IsEmpty())
	{
		// ISM·HISM도 StaticMeshComponent다. 인스턴스마다 메시가 같으므로 컴포넌트 단위로 충분하다.
		const UStaticMeshComponent* MeshComponent = Cast<UStaticMeshComponent>(Component);
		if (const UStaticMesh* HitMesh = MeshComponent ? MeshComponent->GetStaticMesh() : nullptr)
		{
			const FSoftObjectPath HitPath(HitMesh);
			for (const TSoftObjectPtr<UStaticMesh>& Blocked : NonPlaceableMeshes)
			{
				if (Blocked.ToSoftObjectPath() == HitPath) return false;
			}
		}
	}
	if (!NonPlaceableSurfaces.IsEmpty())
	{
		// 물리 재질은 지지면 검사에서만 요청한다(비행 충돌 결과에는 없다).
		if (const UPhysicalMaterial* Material = Hit.PhysMaterial.Get())
		{
			if (NonPlaceableSurfaces.Contains(Material->SurfaceType)) return false;
		}
	}
	return true;
}

EPDHunterTrapLandingResult APDHunterTrap::CheckSurface(const FHitResult& Hit) const
{
	const float MinNormalZ = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(MaxLandingSlopeDegrees, 0.0f, 89.0f)));
	// 충돌면 법선과 쓸기 법선을 함께 본다. 줄기·벽·가지 모서리에 걸친 접촉은 쓸기 법선이 기운다.
	if (Hit.ImpactNormal.Z < MinNormalZ || Hit.Normal.Z < MinNormalZ) return EPDHunterTrapLandingResult::TooSteep;
	return IsPlaceableSurface(Hit) ? EPDHunterTrapLandingResult::Valid : EPDHunterTrapLandingResult::NonPlaceableSurface;
}

EPDHunterTrapLandingResult APDHunterTrap::ValidateLanding(const UWorld& World, const FHitResult& Hit,
	const TArray<AActor*>& IgnoredActors, FTransform& OutLanding) const
{
	// 1) 질의 없는 검사: 막힘·관통·경사·표면.
	if (!Hit.bBlockingHit) return EPDHunterTrapLandingResult::NoHit;
	if (Hit.bStartPenetrating) return EPDHunterTrapLandingResult::Embedded;
	const EPDHunterTrapLandingResult HitSurface = CheckSurface(Hit);
	if (HitSurface != EPDHunterTrapLandingResult::Valid) return HitSurface;

	// 비행 충돌과 같은 채널·응답으로 질의한다. 덫 자신·던진 사냥꾼·붙은 장비는 지지면이 아니다.
	// 기본 객체(투척 예측)에서도 같은 값이 나오도록 크기는 상대 배율로 계산한다.
	const FVector Extent = Body->GetUnscaledBoxExtent() * Body->GetRelativeScale3D().GetAbs();
	const ECollisionChannel Channel = Body->GetCollisionObjectType();
	const FCollisionResponseParams Responses(Body->GetCollisionResponseToChannels());
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDHunterTrapLanding), false);
	Params.AddIgnoredActors(IgnoredActors);
	if (!HasAnyFlags(RF_ClassDefaultObject)) Params.AddIgnoredActor(this);
	Params.bReturnPhysicalMaterial = !NonPlaceableSurfaces.IsEmpty();

	// 2) 지지면: 접촉면이 만드는 평면을 기준으로, 덫 중심과 가장자리 4점 아래를 ±Gap 안에서만 짧게 본다.
	//    중심 한 점은 가지·난간 끝에 반쯤 걸친 경우를 막지 못해 가장자리 4점을 고정으로 더한다(최대 5회).
	//    검사 구간이 짧아 가지·수관을 건너 아래 바닥으로 옮기지 않는다.
	const float Gap = FMath::Max(1.0f, MaxSupportGapCm);
	const FVector Contact = Hit.ImpactPoint;
	const FVector Normal = Hit.ImpactNormal;
	auto PlaneZ = [&Contact, &Normal](const FVector2D& XY)
	{
		return Contact.Z - (Normal.X * (XY.X - Contact.X) + Normal.Y * (XY.Y - Contact.Y)) / Normal.Z;
	};
	// 쓸기 모양의 중심 아래가 덫 중심이다(비행 상자·예측 구 모두 같다).
	const FVector2D Center(Hit.Location.X, Hit.Location.Y);
	const FVector2D Probe(Extent.X * SupportProbeExtentRatio, Extent.Y * SupportProbeExtentRatio);
	const FVector2D Offsets[] = {FVector2D::ZeroVector, {Probe.X, Probe.Y}, {Probe.X, -Probe.Y}, {-Probe.X, Probe.Y}, {-Probe.X, -Probe.Y}};
	FHitResult CenterSupport;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Offsets); ++Index)
	{
		const FVector2D XY = Center + Offsets[Index];
		const double ExpectedZ = PlaneZ(XY);
		FHitResult Support;
		const bool bHit = World.LineTraceSingleByChannel(Support, FVector(XY, ExpectedZ + Gap), FVector(XY, ExpectedZ - Gap),
			Channel, Params, Responses);
		if (!bHit) return Index == 0 ? EPDHunterTrapLandingResult::NoSupport : EPDHunterTrapLandingResult::EdgeUnsupported;
		const EPDHunterTrapLandingResult SupportSurface = CheckSurface(Support);
		if (SupportSurface != EPDHunterTrapLandingResult::Valid) return SupportSurface;
		if (Index == 0) CenterSupport = Support;
	}

	// 3) 덫이 놓일 자리에 다른 충돌체(줄기·뿌리·벽)가 박혀 있지 않은지 한 번 확인한다(지지면에서 살짝 띄운 상자).
	//    지지면 자체의 작은 굴곡은 위 검사가 Gap으로 허용했으므로 중심 지지 컴포넌트는 제외한다.
	const FVector Up = CenterSupport.ImpactNormal;
	const FQuat Rotation = FRotationMatrix::MakeFromZX(Up, FVector::ForwardVector).ToQuat();
	const FVector Location = CenterSupport.ImpactPoint + Up * Extent.Z;
	const FVector ProbeExtent = (Extent - FVector(1.0f)).ComponentMax(FVector(1.0f));
	FCollisionQueryParams OverlapParams = Params;
	OverlapParams.AddIgnoredComponent(CenterSupport.GetComponent());
	if (World.OverlapBlockingTestByChannel(Location + Up * 2.0f, Rotation, Channel, FCollisionShape::MakeBox(ProbeExtent),
		OverlapParams, Responses)) return EPDHunterTrapLandingResult::Embedded;

	OutLanding = FTransform(Rotation, Location);
	return EPDHunterTrapLandingResult::Valid;
}

void APDHunterTrap::HandleProjectileStop(const FHitResult& Hit)
{
	// 같은 정지 알림이 여러 번 와도 착지 판정·제거는 한 번만 한다.
	if (!HasAuthority() || State != EPDHunterTrapState::Flying || IsActorBeingDestroyed()) return;
	// 충돌만으로 착지하지 않는다. 예측과 같은 판정을 실제 충돌로 다시 본다(예상과 다른 물체에 맞았을 때 포함).
	TArray<AActor*> Ignored;
	GetThrowerIgnoredActors(GetOwner(), Ignored);
	FTransform Landing;
	const EPDHunterTrapLandingResult Result = ValidateLanding(*GetWorld(), Hit, Ignored, Landing);
	// 던진 사냥꾼에게 착지 결과를 알린다(실패 시 쿨타임 반환·실패 지점 회피).
	const APDHunter* Thrower = Cast<APDHunter>(GetOwner());
	UPDHunterTrapComponent* ThrowerTraps = Thrower ? Thrower->GetTrapComponent() : nullptr;
	if (Result != EPDHunterTrapLandingResult::Valid)
	{
		if (ThrowerTraps) ThrowerTraps->NotifyTrapLanded(*this, false, Hit.bBlockingHit ? FVector(Hit.ImpactPoint) : GetActorLocation());
		if (CVarHunterTrapLandingDebug.GetValueOnGameThread() > 0)
		{
			UE_LOG(LogTemp, Log, TEXT("[HunterTrap] %s landing rejected: %s on %s"), *GetName(),
				*UEnum::GetValueAsString(Result), *GetNameSafe(Hit.GetComponent()));
			DrawDebugSphere(GetWorld(), Hit.ImpactPoint, 15.0f, 8, FColor::Red, false, 2.0f);
		}
		// 착지 불가: 활성화하지 않고 기존 제거 경로로 정리한다(덫 수는 투척 컴포넌트가 유효성으로 센다).
		Destroy();
		return;
	}
	// 지지면 검사로 확인한 위치·기울기로 맞춘다(보정 폭은 Gap 이내).
	SetActorLocationAndRotation(Landing.GetLocation(), Landing.GetRotation());
	if (ThrowerTraps) ThrowerTraps->NotifyTrapLanded(*this, true, Landing.GetLocation());
	SetState(EPDHunterTrapState::Arming);
	GetWorldTimerManager().SetTimer(StateTimer, this, &ThisClass::Arm, ArmSeconds);
}

void APDHunterTrap::Arm()
{
	SetState(EPDHunterTrapState::Armed);
	Trigger->SetGenerateOverlapEvents(true);
	Trigger->UpdateOverlaps();
	// 활성화 순간 이미 압력판 위에 있던 플레이어도 붙잡는다.
	TryTrigger();
}

void APDHunterTrap::HandleTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	TryTrigger();
}

void APDHunterTrap::TryTrigger()
{
	if (!HasAuthority() || State != EPDHunterTrapState::Armed) return;
	TArray<AActor*> Overlapping;
	Trigger->GetOverlappingActors(Overlapping, APDCharacterBase::StaticClass());
	// 여러 명이 겹쳐도 서버가 중심에 가장 가까운 1명만 확정한다.
	APDCharacterBase* Best = nullptr;
	UAbilitySystemComponent* BestAbilitySystem = nullptr;
	float BestDistance = TNumericLimits<float>::Max();
	for (AActor* Actor : Overlapping)
	{
		APDCharacterBase* Player = CastChecked<APDCharacterBase>(Actor);
		const UPDHealthComponent* Health = Player->GetHealthComponent();
		if (!Player->IsPlayerControlled() || (Health && !Health->IsAlive())) continue;
		UAbilitySystemComponent* PlayerAbilitySystem = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
		if (!PlayerAbilitySystem || PlayerAbilitySystem->HasMatchingGameplayTag(TAG_PD_State_RootProtected)) continue;
		const float Distance = FVector::DistSquared2D(Player->GetActorLocation(), GetActorLocation());
		if (Distance >= BestDistance) continue;
		Best = Player;
		BestAbilitySystem = PlayerAbilitySystem;
		BestDistance = Distance;
	}
	if (Best) Capture(*Best, *BestAbilitySystem);
}

void APDHunterTrap::Capture(APDCharacterBase& Player, UAbilitySystemComponent& PlayerAbilitySystem)
{
	Trigger->SetGenerateOverlapEvents(false);
	CapturedPlayer = &Player;
	CapturedAbilitySystem = &PlayerAbilitySystem;
	// 기존 이동 속도 배율 GE(MultiplyCompound)를 0으로 적용한다. 걷기 속도만 제한하며 점프·Traversal은 막지 않는다.
	const FGameplayEffectSpecHandle Spec = AbilitySystem->MakeOutgoingSpec(UPDGE_MoveSpeedMultiplier::StaticClass(), 1.0f,
		AbilitySystem->MakeEffectContext());
	Spec.Data->SetSetByCallerMagnitude(TAG_PD_Data_MoveSpeed_Multiplier, 0.0f);
	Spec.Data->DynamicGrantedTags.AddTag(TAG_PD_State_Rooted);
	RootHandle = AbilitySystem->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), &PlayerAbilitySystem);

	if (UPDHealthComponent* Health = Player.GetHealthComponent())
	{
		Health->OnLifeStateChanged.AddDynamic(this, &ThisClass::HandleCapturedLifeStateChanged);
	}
	Player.OnDestroyed.AddDynamic(this, &ThisClass::HandleCapturedDestroyed);
	Player.ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::HandleCapturedControllerChanged);
	SetState(EPDHunterTrapState::Triggered);
	MulticastPlayCatchSound(GetActorLocation());
	GetWorldTimerManager().SetTimer(StateTimer, this, &ThisClass::Expire, RootSeconds);
	if (APDHunter* Hunter = Cast<APDHunter>(GetOwner()))
	{
		Hunter->GetCombatComponent()->QueueTrapShot(*this);
		Hunter->PlayVoice(EPDHunterVoice::TrapCatch);
	}
}

void APDHunterTrap::MulticastPlayCatchSound_Implementation(const FVector Location)
{
	PlayTrapSound(CatchSound, Location);
}

void APDHunterTrap::MulticastPlayBreakSound_Implementation(const FVector Location)
{
	PlayTrapSound(BreakSound, Location);
}

void APDHunterTrap::PlayTrapSound(USoundBase* Sound, const FVector& Location)
{
	if (GetNetMode() == NM_DedicatedServer || !Sound) return;
	// 발동·파괴 이벤트에서만 만든다. 덫이 사라져도 끝까지 들리도록 부착하지 않는 위치 사운드를 사용한다.
	if (CatchSoundAttenuation)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, FRotator::ZeroRotator, 1.0f, 1.0f, 0.0f, CatchSoundAttenuation);
		return;
	}
	CatchSoundAttenuation = NewObject<USoundAttenuation>(this);
	FSoundAttenuationSettings& Settings = CatchSoundAttenuation->Attenuation;
	Settings.bAttenuate = true;
	Settings.bSpatialize = true;
	Settings.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
	Settings.AttenuationShape = EAttenuationShape::Sphere;
	Settings.AttenuationShapeExtents = FVector(FMath::Max(0.0f, CatchSoundInnerRadius), 0.0f, 0.0f);
	Settings.FalloffDistance = FMath::Max(1.0f, CatchSoundFalloffDistance);
	UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, FRotator::ZeroRotator,
		1.0f, 1.0f, 0.0f, CatchSoundAttenuation);
}

void APDHunterTrap::ReleaseCapture(const bool bApplyProtection)
{
	APDCharacterBase* Player = CapturedPlayer;
	UAbilitySystemComponent* PlayerAbilitySystem = CapturedAbilitySystem.Get();
	CapturedPlayer = nullptr;
	CapturedAbilitySystem.Reset();
	if (IsValid(Player))
	{
		if (UPDHealthComponent* Health = Player->GetHealthComponent())
		{
			Health->OnLifeStateChanged.RemoveDynamic(this, &ThisClass::HandleCapturedLifeStateChanged);
		}
		Player->OnDestroyed.RemoveDynamic(this, &ThisClass::HandleCapturedDestroyed);
		Player->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleCapturedControllerChanged);
	}
	if (!RootHandle.IsValid()) return;
	if (PlayerAbilitySystem)
	{
		// 이 덫이 적용한 효과만 지운다. 다른 덫·다른 속도 효과는 그대로 둔다.
		PlayerAbilitySystem->RemoveActiveGameplayEffect(RootHandle);
		if (bApplyProtection)
		{
			const FGameplayEffectSpecHandle Spec = AbilitySystem->MakeOutgoingSpec(UPDGE_HunterTrapProtection::StaticClass(), 1.0f,
				AbilitySystem->MakeEffectContext());
			Spec.Data->SetDuration(ProtectionSeconds, true);
			Spec.Data->DynamicGrantedTags.AddTag(TAG_PD_State_RootProtected);
			AbilitySystem->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), PlayerAbilitySystem);
		}
	}
	RootHandle.Invalidate();
}

void APDHunterTrap::HandleDamaged(const FPDDamageEvent& Event)
{
	// 체력이 0이 되는 피해 한 번만 처리한다. 같은 틱의 남은 펠릿은 무시된다.
	if (!Event.DepletedHealth()) return;
	// 총격으로 부서지면 즉시 풀어 준다. 피해 처리 도중이므로 액터 제거는 다음 틱에 한다.
	Trigger->SetGenerateOverlapEvents(false);
	ReleaseCapture(true);
	MulticastPlayBreakSound(GetActorLocation());
	GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::Expire);
}

void APDHunterTrap::HandleCapturedLifeStateChanged(EPDLifeState PreviousState, const EPDLifeState NewState)
{
	if (NewState != EPDLifeState::Alive) Destroy();
}

void APDHunterTrap::HandleCapturedDestroyed(AActor* DestroyedActor)
{
	Destroy();
}

void APDHunterTrap::HandleCapturedControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	// 탈출(관전 전환)·접속 종료로 플레이어 컨트롤러를 잃은 경우만 푼다. 다른 플레이어 컨트롤러로 바뀌면 유지한다.
	if (!IsValid(NewController) || !NewController->IsPlayerController()) Destroy();
}

void APDHunterTrap::Expire()
{
	Destroy();
}
