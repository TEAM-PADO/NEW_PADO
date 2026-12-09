#include "PDOcto.h"

#include "PDOctoAIController.h"
#include "PDOctoAttackComponent.h"
#include "PDOctoConfigData.h"
#include "PDOctoPhaseComponent.h"
#include "PADO/AI/Boss/PDBossArena.h"
#include "Components/CapsuleComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace PDOctoIdleRules
{
	/** 대기 동작 섞임 시간. */
	constexpr float BlendSeconds = 0.25f;
}

APDOcto::APDOcto(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AIControllerClass = APDOctoAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	Attack = CreateDefaultSubobject<UPDOctoAttackComponent>(TEXT("Attack"));
	Phase = CreateDefaultSubobject<UPDOctoPhaseComponent>(TEXT("Phase"));
	// 카르카스 최종 보스: 처치하면 레이드를 클리어로 종료한다.
	bEndsRaidOnDeath = true;
	// Body armor makes AP worthwhile; the unarmored head rewards aimed shots.
	MaxHealthByStartingPlayerCount = {2000.0f, 3400.0f, 4800.0f, 6000.0f};
	BodyArmorGrade = 2;
	HeadArmorGrade = 0;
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
	// 천장 좀비 낙하: 예고 중인 것은 취소하고, 죽었을 때는 떨어진 좀비도 모두 사망 처리한다(사망 영상에 남지 않게).
	if (Attack) Attack->ClearZombieDrop(IsDead());
	// 변신 중이면 2페이즈 크기로 바로 끝내고 무적을 푼다(사망은 변신 중에 일어나지 않는다: 무적).
	if (Phase) Phase->StopTransform();
	StopIdleMotion();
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

float APDOcto::GetUpperBodyAimYaw(const AActor* OctoActor)
{
	const APDOcto* Octo = Cast<APDOcto>(OctoActor);
	return Octo && Octo->Attack ? Octo->Attack->GetThrowAimYaw() : 0.0f;
}

// ---------------------------------------------------------------------------
// 대기 동작 (서버가 고르고 모든 기기가 재생)

float APDOcto::PlayIdleMotion(const int32 Index)
{
	if (!HasAuthority()) return 0.0f;
	const TArray<FPDOctoAnimClip>& Motions = GetConfig().IdleMotions;
	if (!Motions.IsValidIndex(Index) || !Motions[Index].IsValidClip() || Motions[Index].GetLength() <= 0.0f) return 0.0f;
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	IdleMotion.Index = static_cast<int8>(Index);
	++IdleMotion.Serial;
	IdleMotion.StartServerTime = GameState ? static_cast<float>(GameState->GetServerWorldTimeSeconds()) : (World ? World->GetTimeSeconds() : 0.0f);
	PresentIdleMotion();
	ForceNetUpdate();
	return Motions[Index].GetLength();
}

void APDOcto::StopIdleMotion()
{
	if (!HasAuthority() || IdleMotion.Index == INDEX_NONE) return;
	IdleMotion.Index = INDEX_NONE;
	++IdleMotion.Serial;
	PresentIdleMotion();
	ForceNetUpdate();
}

void APDOcto::OnRep_IdleMotion()
{
	PresentIdleMotion();
}

void APDOcto::PresentIdleMotion()
{
	if (GetNetMode() == NM_DedicatedServer) return;
	GetWorldTimerManager().ClearTimer(IdleMotionStopTimer);
	const TArray<FPDOctoAnimClip>& Motions = GetConfig().IdleMotions;
	if (!Motions.IsValidIndex(IdleMotion.Index))
	{
		StopIdleMontage();
		return;
	}
	const FPDOctoAnimClip& Clip = Motions[IdleMotion.Index];
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	const float Now = GameState ? static_cast<float>(GameState->GetServerWorldTimeSeconds()) : (World ? World->GetTimeSeconds() : 0.0f);
	// 늦게 받은 참가자는 흐른 만큼 앞에서 시작한다. 이미 끝났으면 재생하지 않는다.
	const float Elapsed = FMath::Max(0.0f, Now - IdleMotion.StartServerTime);
	const float Remaining = Clip.GetLength() - Elapsed;
	if (!AnimInstance || !Clip.IsValidClip() || Remaining <= 0.0f)
	{
		StopIdleMontage();
		return;
	}
	// 섹션 끝에서 다음 섹션으로 흘러가지 않게 끊고, 끝에서 기본 자세로 되돌린다
	// (자동 블렌드 아웃을 켠 몽타주는 끝나기 전에 이미 빠지기 시작한다).
	FMontageBlendSettings BlendSettings;
	BlendSettings.Blend.BlendTime = PDOctoIdleRules::BlendSeconds;
	AnimInstance->Montage_PlayWithBlendSettings(Clip.Montage, BlendSettings, 1.0f, EMontagePlayReturnType::MontageLength,
		Clip.GetStartSeconds() + Elapsed, true);
	AnimInstance->Montage_SetNextSection(Clip.Section, NAME_None, Clip.Montage);
	IdleMontage = Clip.Montage;
	GetWorldTimerManager().SetTimer(IdleMotionStopTimer, this, &ThisClass::StopIdleMontage, Remaining, false);
}

void APDOcto::StopIdleMontage()
{
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (UAnimMontage* Montage = IdleMontage.Get(); Montage && AnimInstance) AnimInstance->Montage_Stop(PDOctoIdleRules::BlendSeconds, Montage);
	IdleMontage.Reset();
}

bool APDOcto::GetArenaBounds(FVector& OutCenter, FVector& OutExtent) const
{
	if (!IsValid(Arena)) return false;
	// 구역 상자는 충돌이 없을 수 있으므로 충돌 여부와 관계없이 경계를 잰다.
	Arena->GetActorBounds(false, OutCenter, OutExtent);
	return true;
}

void APDOcto::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, IdleMotion);
}
