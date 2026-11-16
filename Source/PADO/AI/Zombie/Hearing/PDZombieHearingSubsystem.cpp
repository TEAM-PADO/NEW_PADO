#include "PDZombieHearingSubsystem.h"

#include "PADO/AI/Noise/PDNoiseMessage.h"
#include "PADO/AI/Zombie/PDZombie.h"
#include "PADO/AI/Zombie/PDZombieController.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDZombieHearing, Log, All);

namespace PDZombieHearingRules
{
	ENoiseKind Classify(const FName NoiseTag)
	{
		static const FName Gunshot(TEXT("Gunshot"));
		static const FName Explosion(TEXT("Explosion"));
		if (NoiseTag == Gunshot) return ENoiseKind::Gunshot;
		if (NoiseTag == Explosion) return ENoiseKind::Explosion;
		return ENoiseKind::None;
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
}

void UPDZombieHearingSubsystem::Deinitialize()
{
	if (NoiseListener.IsValid()) NoiseListener.Unregister();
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
	if (Kind == ENoiseKind::None || !Source) return;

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
