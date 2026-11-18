#include "PDZombieHearingSubsystem.h"

#include "PADO/AI/Noise/PDNoiseMessage.h"
#include "PADO/Character/PDRunNoiseComponent.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/AI/Zombie/PDZombieBalanceData.h"
#include "PADO/AI/Zombie/PDZombieController.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "TPSCharacterMovementComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieHearing, Log, All);

namespace PDZombieHearingRules
{
	ENoiseKind Classify(const FName NoiseTag)
	{
		static const FName Gunshot(TEXT("Gunshot"));
		static const FName Explosion(TEXT("Explosion"));
		if (NoiseTag == Gunshot) return ENoiseKind::Gunshot;
		if (NoiseTag == Explosion) return ENoiseKind::Explosion;
		// 플레이어 달리기 소리(엔진 청각, 반경 3m)는 좀비 발소리 규칙으로 대신한다.
		if (NoiseTag == UPDRunNoiseComponent::NoiseTag || NoiseTag == FootstepNoiseTag) return ENoiseKind::Footstep;
		return ENoiseKind::None;
	}

	const FName FootstepNoiseTag(TEXT("Footstep"));

	EFootstep ClassifyFootstep(const bool bMovingOnGround, const float Speed2D, const bool bCrouching, const bool bSlowWalkRequested,
		const bool bSprinting, const float WalkingSpeed)
	{
		if (!bMovingOnGround || Speed2D < 10.0f) return EFootstep::None;
		if (bCrouching) return EFootstep::Crouch;
		if (bSprinting) return EFootstep::Sprint;
		if (bSlowWalkRequested || Speed2D <= WalkingSpeed) return EFootstep::Walk;
		return EFootstep::Run;
	}
}

bool UPDZombieHearingSubsystem::HasServerAuthority() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

void UPDZombieHearingSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!HasServerAuthority() || !UGameplayMessageSubsystem::HasInstance(&InWorld)) return;
	NoiseListener = UGameplayMessageSubsystem::Get(&InWorld).RegisterListener(
		TAG_PD_Message_AI_Noise, this, &ThisClass::HandleNoiseMessage);
	ScheduleFootstepCheck();
}

void UPDZombieHearingSubsystem::Deinitialize()
{
	if (NoiseListener.IsValid()) NoiseListener.Unregister();
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(FootstepTimer);
	Super::Deinitialize();
}

void UPDZombieHearingSubsystem::HandleNoiseMessage(FGameplayTag Channel, const FPDNoiseMessage& Message)
{
	ReceiveNoise(Message);
}

bool UPDZombieHearingSubsystem::FindShotEnd(const APawn& Shooter, FVector& OutEnd) const
{
	const UWorld* World = GetWorld();
	if (!World) return false;
	// 서버가 아는 쏜 사람의 시점과 조준 방향. 탄 퍼짐·반동은 반영하지 않는다(근처 탄 거리의 여유로 보완).
	FVector ViewLocation;
	FRotator ViewRotation;
	Shooter.GetActorEyesViewPoint(ViewLocation, ViewRotation);
	const FVector TraceEnd = ViewLocation + ViewRotation.Vector() * PDZombieHearingRules::ShotTraceDistance;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDZombieNearMiss), false, &Shooter);
	FHitResult Hit;
	OutEnd = World->LineTraceSingleByChannel(Hit, ViewLocation, TraceEnd, PDCollisionChannel::Weapon, Params) ? Hit.ImpactPoint : TraceEnd;
	return true;
}

void UPDZombieHearingSubsystem::ReceiveNoise(const FPDNoiseMessage& Message)
{
	using namespace PDZombieHearingRules;
	if (!HasServerAuthority()) return;
	const ENoiseKind Kind = Classify(Message.NoiseTag);
	APawn* Source = Cast<APawn>(Message.Instigator);
	if (Kind == ENoiseKind::None || Kind == ENoiseKind::Footstep || !Source) return;

	// 총성은 총구에서 조준점까지를 탄이 지나간 선으로 본다.
	FVector ShotEnd = FVector::ZeroVector;
	const bool bHasShotPath = Kind == ENoiseKind::Gunshot && FindShotEnd(*Source, ShotEnd);
	int32 Heard = 0;
	int32 NearMiss = 0;
	for (TActorIterator<APDZombie> It(GetWorld()); It; ++It)
	{
		APDZombie* Zombie = *It;
		APDZombieController* AI = Zombie ? Cast<APDZombieController>(Zombie->GetController()) : nullptr;
		// 적대 대상(플레이어)이 낸 소리만 듣는다. 파견 좀비는 소리를 조사하지 않는다.
		if (!AI || !Zombie->IsAlive() || AI->IsDispatched() || !AI->IsHostile(Source)) continue;
		const FVector Location = Zombie->GetActorLocation();
		if (bHasShotPath && Zombie->GetNearMissRange() > 0.0f &&
			FMath::PointDistToSegment(Location, Message.Location, ShotEnd) <= Zombie->GetNearMissRange())
		{
			AI->NoticeDamageSource(*Source);
			++NearMiss;
		}
		const float Range = Kind == ENoiseKind::Gunshot ? Zombie->GetGunshotHearingRange() : Zombie->GetExplosionHearingRange();
		if (Range > 0.0f && FVector::DistSquared(Location, Message.Location) <= FMath::Square(Range))
		{
			AI->InvestigateNoise(Message.Location, Message.NoiseTag);
			++Heard;
		}
	}
	UE_LOG(LogPDZombieHearing, Verbose, TEXT("%s from %s: heard %d, near miss %d"), *Message.NoiseTag.ToString(),
		*GetNameSafe(Source), Heard, NearMiss);
}

void UPDZombieHearingSubsystem::ScheduleFootstepCheck()
{
	// 확인할 때마다 다음을 예약해, 밸런스 데이터의 간격을 PIE 중에 바꿔도 바로 따른다.
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(FootstepTimer, FTimerDelegate::CreateUObject(this, &ThisClass::CheckFootsteps),
			FMath::Max(0.1f, UPDZombieBalanceData::Get().FootstepCheckInterval), false);
	}
}

void UPDZombieHearingSubsystem::CheckFootsteps()
{
	using namespace PDZombieHearingRules;
	if (!HasServerAuthority()) return;
	ScheduleFootstepCheck();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		ACharacter* Body = It->IsValid() ? Cast<ACharacter>(It->Get()->GetPawn()) : nullptr;
		const UTPSCharacterMovementComponent* Movement = Body ? Cast<UTPSCharacterMovementComponent>(Body->GetCharacterMovement()) : nullptr;
		if (!Movement) continue;
		const EFootstep Kind = ClassifyFootstep(Movement->IsMovingOnGround(), Body->GetVelocity().Size2D(), Movement->IsCrouching(),
			Movement->IsWalkingRequested() || Movement->IsAimingRequested(), Movement->IsSprinting(), Movement->WalkingSpeed);
		HandleFootstep(*Body, Kind);
	}
}

void UPDZombieHearingSubsystem::HandleFootstep(APawn& Player, const PDZombieHearingRules::EFootstep Kind)
{
	using namespace PDZombieHearingRules;
	if (!HasServerAuthority() || Kind == EFootstep::None) return;
	const FVector Location = Player.GetActorLocation();
	for (TActorIterator<APDZombie> It(GetWorld()); It; ++It)
	{
		APDZombie* Zombie = *It;
		APDZombieController* AI = Zombie ? Cast<APDZombieController>(Zombie->GetController()) : nullptr;
		// 한 번 들은 좀비는 다시 듣기 대기 동안 새 위치를 받지 않는다(실시간 위치 추적 방지).
		if (!AI || !Zombie->IsAlive() || AI->IsDispatched() || !AI->CanHearFootstep() || !AI->IsHostile(&Player)) continue;
		const float Range = Kind == EFootstep::Sprint ? Zombie->GetSprintFootstepHearingRange()
			: Kind == EFootstep::Run ? Zombie->GetRunFootstepHearingRange()
			: Kind == EFootstep::Walk ? Zombie->GetWalkFootstepHearingRange()
			: Zombie->GetCrouchFootstepHearingRange();
		const float DistSquared = FVector::DistSquared(Zombie->GetActorLocation(), Location);
		if (Range <= 0.0f || DistSquared > FMath::Square(Range)) continue;
		// 벽·바닥 너머는 줄어든 거리 안에서만 듣는다. 줄어든 거리 안이면 선 추적을 하지 않는다.
		const float OccludedRange = Range * Zombie->GetFootstepOccludedRangeScale();
		if (DistSquared > FMath::Square(OccludedRange) && IsFootstepBlocked(*Zombie, Player)) continue;
		AI->HearFootstep(Location);
	}
}

bool UPDZombieHearingSubsystem::IsFootstepBlocked(const APawn& Listener, const APawn& Player) const
{
	const UWorld* World = GetWorld();
	if (!World) return false;
	// 시야와 같은 기준(Visibility)으로 좀비 눈에서 플레이어 몸 중심까지 막혔는지 본다. 캐릭터는 이 채널을 막지 않는다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDZombieFootstepOcclusion), false, &Listener);
	Params.AddIgnoredActor(&Player);
	return World->LineTraceTestByChannel(Listener.GetPawnViewLocation(), Player.GetActorLocation(), ECC_Visibility, Params);
}