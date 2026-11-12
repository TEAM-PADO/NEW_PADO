#include "PDHunterTrap.h"

#include "PDHunter.h"
#include "PDHunterCombatComponent.h"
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
	if (AActor* Thrower = GetOwner())
	{
		TArray<AActor*> Ignored;
		Thrower->GetAttachedActors(Ignored, true, true);
		Ignored.Add(Thrower);
		for (AActor* Actor : Ignored) Body->IgnoreActorWhenMoving(Actor, true);
	}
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
}

void APDHunterTrap::OnRep_State()
{
	// 처음 받은 비행 상태는 기본값과 같아 알림이 없다. 비행 연출은 BP의 BeginPlay에서 시작한다.
	BP_TrapStateChanged(State);
}

void APDHunterTrap::HandleProjectileStop(const FHitResult& Hit)
{
	if (State != EPDHunterTrapState::Flying) return;
	// 벽·천장에 막혀 멈추면 공중에서 활성화하지 않고 착지 불가로 제거한다.
	if (Hit.ImpactNormal.Z < FloorNormalZ)
	{
		Destroy();
		return;
	}
	SetActorRotation(FRotationMatrix::MakeFromZX(Hit.ImpactNormal, GetActorForwardVector()).Rotator());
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
	GetWorldTimerManager().SetTimer(StateTimer, this, &ThisClass::Expire, RootSeconds);
	if (const APDHunter* Hunter = Cast<APDHunter>(GetOwner())) Hunter->GetCombatComponent()->QueueTrapShot(*this);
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
