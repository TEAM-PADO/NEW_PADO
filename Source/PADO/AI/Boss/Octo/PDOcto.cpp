#include "PDOcto.h"

#include "PDOctoAIController.h"
#include "PDOctoAttackComponent.h"
#include "PDOctoConfigData.h"
#include "PDOctoPhaseComponent.h"
#include "PADO/AI/Boss/PDBossArena.h"
#include "Components/CapsuleComponent.h"

APDOcto::APDOcto(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AIControllerClass = APDOctoAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	Attack = CreateDefaultSubobject<UPDOctoAttackComponent>(TEXT("Attack"));
	Phase = CreateDefaultSubobject<UPDOctoPhaseComponent>(TEXT("Phase"));
}

float APDOcto::GetSurfaceDistance2D(const AActor& Other) const
{
	float OtherRadius = 0.0f;
	float OtherHalfHeight = 0.0f;
	Other.GetSimpleCollisionCylinder(OtherRadius, OtherHalfHeight);
	const float CenterDistance = FVector::Dist2D(GetActorLocation(), Other.GetActorLocation());
	return FMath::Max(0.0f, CenterDistance - GetCapsuleComponent()->GetScaledCapsuleRadius() - OtherRadius);
}

void APDOcto::MoveBlockedBy(const FHitResult& Impact)
{
	Super::MoveBlockedBy(Impact);
	if (Attack) Attack->NotifyMoveBlocked(Impact);
}

void APDOcto::StopBossActions_Implementation()
{
	Super::StopBossActions_Implementation();
	if (Attack) Attack->CancelAttack();
	// 바닥·손·비행·꽂힌 돌을 모두 없앤다(끝난 투척의 꽂힌 돌 포함).
	if (Attack) Attack->ClearRocks();
	// 변신 중이면 2페이즈 크기로 바로 끝내고 무적을 푼다(사망은 변신 중에 일어나지 않는다: 무적).
	if (Phase) Phase->StopTransform();
}

const UPDOctoConfigData& APDOcto::GetConfig() const
{
	if (Phase)
	{
		if (const UPDOctoConfigData* Phase2Config = Phase->GetPhase2Config()) return *Phase2Config;
	}
	return GetBaseConfig();
}

const UPDOctoConfigData& APDOcto::GetBaseConfig() const
{
	return Config ? *Config : *GetDefault<UPDOctoConfigData>();
}

void APDOcto::BeginPlay()
{
	Super::BeginPlay();
	// 캡슐 중심이 아닌 발 위치를 저장한다. 귀환 이동과 도착 판정이 NavMesh 높이를 기준으로 한다.
	HomeLocation = GetNavAgentLocation();
	HomeRotation = FRotator(0.0f, GetActorRotation().Yaw, 0.0f);
	if (!HasAuthority()) return;
	if (!IsValid(Arena))
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: Octo Arena is not assigned. No player is a valid target until it is set."), *GetName());
	}
	if (!Config)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: Octo Config is not assigned. Using C++ default values."), *GetName());
	}
}

void APDOcto::GetSightViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	// 캡슐(루트) 위치와 몸 Yaw만 쓴다. 본·소켓 조회 없이 계산하므로 애니메이션 흔들림이 시야에 섞이지 않는다.
	OutLocation = GetActorLocation() + FVector(0.0f, 0.0f, GetConfig().SightEyeHeightOffset);
	OutRotation = FRotator(0.0f, GetActorRotation().Yaw, 0.0f);
}

void APDOcto::GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	GetSightViewPoint(OutLocation, OutRotation);
}

bool APDOcto::IsInsideArena(const FVector& Location) const
{
	// 구역 참조를 빠뜨린 배치가 맵 어디서든 교전하지 않도록 구역 밖으로 본다.
	return IsValid(Arena) && Arena->ContainsLocation2D(Location);
}

float APDOcto::GetLocomotionSpeedScale() const
{
	return Phase ? FMath::Max(Phase->GetGrowthScale(), KINDA_SMALL_NUMBER) : 1.0f;
}

float APDOcto::GetLocomotionGroundSpeed(const AActor* MovingActor)
{
	if (!MovingActor) return 0.0f;
	const float Speed = static_cast<float>(MovingActor->GetVelocity().Size2D());
	const APDOcto* Octo = Cast<APDOcto>(MovingActor);
	return Octo ? Speed / Octo->GetLocomotionSpeedScale() : Speed;
}
