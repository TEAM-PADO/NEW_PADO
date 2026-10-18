#include "PDBigOne.h"

#include "PDBigOneAIController.h"
#include "PADO/AI/Boss/PDBossArena.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Character/PDCharacterBase.h"
#include "AIController.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

APDBigOne::APDBigOne(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	AIControllerClass = APDBigOneAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void APDBigOne::BeginPlay()
{
	// 공통 기반이 피해 참여를 먼저 기록하도록 Super 이후에 구독한다.
	Super::BeginPlay();
	// 캡슐 중심이 아닌 발 위치를 저장한다. 큰 캡슐의 중심은 NavMesh 투영 범위를 벗어나 복귀 경로를 찾지 못한다.
	HomeLocation = GetNavAgentLocation();
	if (!HasAuthority()) return;
	if (!IsValid(Arena))
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: Boss Arena is not assigned."), *GetName());
	}
	if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
		}
	}
}

void APDBigOne::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(AttackTimer);
	if (const UPDAbilitySystemComponent* ASC = GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			HealthSet->OnDamaged.Remove(DamagedHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

bool APDBigOne::IsInsideArena(const FVector& Location) const
{
	return IsValid(Arena) && Arena->ContainsLocation2D(Location);
}

void APDBigOne::HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser,
	const FGameplayEffectSpec& EffectSpec, const float Damage, const float OldHealth, const float NewHealth)
{
	if (!HasAuthority() || Damage <= 0.0f || NewHealth <= 0.0f || !IsAlive()) return;
	// 잠듦: 첫 유효 피격으로 기상한다. 기상 3초 대기는 StateTree가 맡고, 추가 피격은 다시 시작하지 않는다.
	// 복귀 중: 기존 체력과 참여 기록으로 전투를 재개한다.
	const EPDBossEncounterPhase Phase = GetEncounterPhase();
	if (Phase == EPDBossEncounterPhase::Dormant || Phase == EPDBossEncounterPhase::Returning)
	{
		SetEncounterPhase(EPDBossEncounterPhase::Engaged);
	}
}

void APDBigOne::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDBigOne, AttackState);
}

bool APDBigOne::IsWithinConeRange(const AActor* Target) const
{
	// 캡슐 표면 사이의 수평 거리로 계산한다.
	const float SurfaceDistance = FVector::Dist2D(GetActorLocation(), Target->GetActorLocation()) -
		GetSimpleCollisionRadius() - Target->GetSimpleCollisionRadius();
	return SurfaceDistance <= ConeRange;
}

bool APDBigOne::CanStartAttack(const AActor* Target) const
{
	return HasAuthority() && IsValid(Target) && !IsAttacking() &&
		GetWorld()->GetTimeSeconds() >= NextConeTime && IsWithinConeRange(Target);
}

bool APDBigOne::StartAttack(AActor* Target)
{
	if (!IsAlive() || GetEncounterPhase() != EPDBossEncounterPhase::Engaged || !CanStartAttack(Target)) return false;

	// 결정 순간 표적을 향해 한 번 회전하고 방향을 고정한다. 이후 표적을 따라 돌지 않는다.
	FVector Direction = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) Direction = GetActorForwardVector().GetSafeNormal2D();
	const FRotator LockedRotation(0.0f, Direction.Rotation().Yaw, 0.0f);
	if (AController* BossController = GetController())
	{
		if (AAIController* AI = Cast<AAIController>(BossController)) AI->StopMovement();
		BossController->SetControlRotation(LockedRotation);
	}
	SetActorRotation(LockedRotation);

	SetAttackState(EPDBigOneAttackPattern::Cone, Direction);
	GetWorldTimerManager().SetTimer(AttackTimer, this, &ThisClass::ExecuteCone,
		FMath::Max(ConeTelegraphSeconds, KINDA_SMALL_NUMBER), false);
	return true;
}

void APDBigOne::ExecuteCone()
{
	if (!HasAuthority() || !IsAlive() || AttackState.Pattern != EPDBigOneAttackPattern::Cone) return;
	NextConeTime = GetWorld()->GetTimeSeconds() + ConeCooldownSeconds;
	ApplyConeDamage();
	FinishAttack(ConeRecoverySeconds);
}

void APDBigOne::ApplyConeDamage()
{
	UPDAbilitySystemComponent* SourceASC = GetPDAbilitySystemComponent();
	if (!SourceASC) return;

	// 살아 있거나 기절한 플레이어가 후보다. 플레이어는 벽 검사에서 서로를 가리지 않는다.
	TArray<APDCharacterBase*> Candidates;
	TArray<AActor*> IgnoredActors;
	IgnoredActors.Add(this);
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APDCharacterBase* Candidate = It->IsValid() ? Cast<APDCharacterBase>(It->Get()->GetPawn()) : nullptr;
		if (!Candidate || Candidate->IsDead()) continue;
		Candidates.AddUnique(Candidate);
		IgnoredActors.Add(Candidate);
	}

	const float MinDot = FMath::Cos(FMath::DegreesToRadians(ConeAngleDegrees * 0.5f));
	// 후보마다 한 번만 검사하므로 한 공격에서 플레이어별 피해는 최대 1회다.
	for (APDCharacterBase* Candidate : Candidates)
	{
		if (!IsWithinConeRange(Candidate)) continue;
		const FVector ToCandidate = (Candidate->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (FVector::DotProduct(AttackState.LockedDirection, ToCandidate) < MinDot) continue;
		if (!HasClearLine(Candidate, IgnoredActors)) continue;
		if (UPDAbilitySystemComponent* TargetASC = Candidate->GetPDAbilitySystemComponent())
		{
			UPDGE_Damage::ApplyDamage(*SourceASC, *TargetASC, ConeDamage, this);
		}
	}
}

bool APDBigOne::HasClearLine(const AActor* Target, const TArray<AActor*>& IgnoredActors) const
{
	// 보스 공격 위치에서 플레이어 몸통 중앙까지 Visibility 선 검사 한 번. 막히면 피해가 없다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDBigOneConeCover), false, this);
	Params.AddIgnoredActors(IgnoredActors);
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByChannel(Hit, GetActorLocation(), Target->GetActorLocation(),
		ECC_Visibility, Params);
}

void APDBigOne::FinishAttack(const float RecoverySeconds)
{
	GetWorldTimerManager().ClearTimer(AttackTimer);
	LastAttackRecoverySeconds = RecoverySeconds;
	SetAttackState(EPDBigOneAttackPattern::None, AttackState.LockedDirection);
}

void APDBigOne::StopBossActions_Implementation()
{
	// 사망·레이드 종료는 즉시 중단하고, 중앙 도착 초기화는 공격 타이머까지 초기화한다.
	GetWorldTimerManager().ClearTimer(AttackTimer);
	NextConeTime = 0.0f;
	LastAttackRecoverySeconds = 0.0f;
	if (IsAttacking()) SetAttackState(EPDBigOneAttackPattern::None, AttackState.LockedDirection);
}

void APDBigOne::SetAttackState(const EPDBigOneAttackPattern Pattern, const FVector& LockedDirection)
{
	AttackState.Pattern = Pattern;
	AttackState.LockedDirection = LockedDirection;
	BP_AttackStateChanged(AttackState);
	ForceNetUpdate();
}

void APDBigOne::OnRep_AttackState()
{
	BP_AttackStateChanged(AttackState);
}
