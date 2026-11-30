#include "PDAIThreatMemoryComponent.h"

#include "PADO/AI/PDAIAim.h"
#include "PADO/AI/Noise/PDAIShotNoticeSubsystem.h"
#include "PADO/AI/Noise/PDAIShotReconstruction.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "AIController.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Sight.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "VisualLogger/VisualLogger.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDAIThreatMemory, Log, All);

namespace PDAIThreatMemory
{
	/** 동료 정보·소리로 Unseen 기록을 처음 만들 때의 인지값. 시야에 들어오면 처음보다 빨리 확정한다. */
	constexpr float HeardAwareness = 0.35f;
	/** 시야에서 놓친 순간의 인지값. 같은 위협을 다시 보면 빨리 확정한다. */
	constexpr float LostAwareness = 0.6f;
	/** 이 시간 안에 같은 위치 정보가 다시 들어오면 오차가 더 큰 쪽은 버린다(같은 소리가 두 경로로 오는 경우). */
	constexpr double FreshInfoSeconds = 0.3;
	/** 놓친 뒤 이 시간 안에 다시 확정하면 피킹으로 센다. */
	constexpr double ReacquireWindowSeconds = 6.0;
}

UPDAIThreatMemoryComponent::UPDAIThreatMemoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
	FRichCurve* Curve = DetectionSecondsByDistance.GetRichCurve();
	Curve->AddKey(0.0f, 0.12f);
	Curve->AddKey(800.0f, 0.3f);
	Curve->AddKey(2000.0f, 0.75f);
	Curve->AddKey(4000.0f, 1.7f);
	Curve->AddKey(6000.0f, 2.8f);
	NoiseErrorRatioByTag.Add(TEXT("Gunshot"), 0.08f);
	NoiseErrorRatioByTag.Add(TEXT("Explosion"), 0.06f);
	NoiseErrorRatioByTag.Add(TEXT("Run"), 0.2f);
}

void UPDAIThreatMemoryComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UPDAIShotNoticeSubsystem* Shots = UWorld::GetSubsystem<UPDAIShotNoticeSubsystem>(GetWorld()))
	{
		Shots->Register(*this);
	}
}

void UPDAIThreatMemoryComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPDAIShotNoticeSubsystem* Shots = UWorld::GetSubsystem<UPDAIShotNoticeSubsystem>(GetWorld()))
	{
		Shots->Unregister(*this);
	}
	Records.Reset();
	Super::EndPlay(EndPlayReason);
}

APawn* UPDAIThreatMemoryComponent::GetObserver() const
{
	const AController* Controller = Cast<AController>(GetOwner());
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	return Pawn ? Pawn : Cast<APawn>(GetOwner());
}

double UPDAIThreatMemoryComponent::Now() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

bool UPDAIThreatMemoryComponent::IsHostile(AActor* Candidate) const
{
	if (!IsValid(Candidate) || Candidate == GetObserver()) return false;
	if (HostilityFilter) return HostilityFilter(Candidate);
	const APawn* Pawn = Cast<APawn>(Candidate);
	return Pawn && Pawn->IsPlayerControlled();
}

bool UPDAIThreatMemoryComponent::IsIncapacitated(const AActor& Target)
{
	const APDCharacterBase* Character = Cast<APDCharacterBase>(&Target);
	const UPDHealthComponent* Health = Character ? Character->GetHealthComponent() : nullptr;
	return Health && !Health->IsAlive();
}

namespace
{
	bool IsDeadActor(const AActor& Target)
	{
		const APDCharacterBase* Character = Cast<APDCharacterBase>(&Target);
		const UPDHealthComponent* Health = Character ? Character->GetHealthComponent() : nullptr;
		return Health && Health->IsDead();
	}
}

FPDAIThreatRecord* UPDAIThreatMemoryComponent::FindMutable(const AActor* Target)
{
	return Records.FindByPredicate([Target](const FPDAIThreatRecord& Record) { return Record.Actor.Get() == Target; });
}

const FPDAIThreatRecord* UPDAIThreatMemoryComponent::Find(const AActor* Target) const
{
	return Records.FindByPredicate([Target](const FPDAIThreatRecord& Record) { return Record.Actor.Get() == Target; });
}

FPDAIThreatRecord& UPDAIThreatMemoryComponent::FindOrAdd(AActor& Target)
{
	if (FPDAIThreatRecord* Existing = FindMutable(&Target)) return *Existing;
	FPDAIThreatRecord& Record = Records.AddDefaulted_GetRef();
	Record.Actor = &Target;
	Record.State = EPDAIThreatState::Unseen;
	Record.KnownLocation = Target.GetActorLocation();
	Record.LocationError = MaxLocationError;
	return Record;
}

void UPDAIThreatMemoryComponent::GetSightLimits(float& OutMaxDistance, float& OutLoseDistance, float& OutHalfAngle) const
{
	OutMaxDistance = MaxSightDistance;
	OutLoseDistance = FMath::Max(MaxSightDistance, LoseSightDistance);
	OutHalfAngle = PeripheralHalfAngle;
	if (!bUsePerceptionSightConfig) return;
	const AAIController* Controller = Cast<AAIController>(GetOwner());
	const UAIPerceptionComponent* Perception = Controller ? Controller->GetAIPerceptionComponent() : nullptr;
	const UAISenseConfig_Sight* Sight = Perception ? Perception->GetSenseConfig<UAISenseConfig_Sight>() : nullptr;
	if (!Sight) return;
	OutMaxDistance = Sight->SightRadius;
	OutLoseDistance = FMath::Max(Sight->SightRadius, Sight->LoseSightRadius);
	OutHalfAngle = Sight->PeripheralVisionAngleDegrees;
}

float UPDAIThreatMemoryComponent::TraceVisibleFraction(const APawn& Observer, const FVector& Eye, AActor& Target, const bool bStopAtFirst) const
{
	UWorld* World = GetWorld();
	if (!World) return 0.0f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAIThreatSight), true, &Observer);
	if (const AActor* Owner = GetOwner()) Params.AddIgnoredActor(Owner);
	TArray<AActor*> Attached;
	Observer.GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	// 머리·가슴·골반. 뼈가 없는 표적은 모두 몸 중심 근처가 된다.
	const FVector Points[] = {
		PDAIAim::GetPoint(Target, TEXT("head")),
		PDAIAim::GetPoint(Target, NAME_None),
		PDAIAim::GetPoint(Target, TEXT("pelvis")),
	};
	int32 Visible = 0;
	for (const FVector& Point : Points)
	{
		FHitResult Hit;
		const bool bBlocked = World->LineTraceSingleByChannel(Hit, Eye, Point, ECC_Visibility, Params);
		const AActor* HitActor = Hit.GetActor();
		if (!bBlocked || HitActor == &Target || (HitActor && HitActor->IsOwnedBy(&Target)))
		{
			++Visible;
			if (bStopAtFirst) return 1.0f;
		}
	}
	return static_cast<float>(Visible) / UE_ARRAY_COUNT(Points);
}

float UPDAIThreatMemoryComponent::GetDetectionSeconds(const FPDAIThreatRecord& Record, AActor& Target,
	const float Distance, const float AngleRatio) const
{
	const FRichCurve* Curve = DetectionSecondsByDistance.GetRichCurveConst();
	float Seconds = Curve && !Curve->IsEmpty() ? Curve->Eval(Distance) : 0.5f;
	Seconds *= FMath::Lerp(1.0f, FMath::Max(1.0f, EdgeOfViewMultiplier), FMath::Clamp(AngleRatio, 0.0f, 1.0f));
	if (const ACharacter* Character = Cast<ACharacter>(&Target); Character && Character->bIsCrouched)
	{
		Seconds *= CrouchedTargetMultiplier;
	}
	const float Speed = Target.GetVelocity().Size2D();
	if (Speed <= StillSpeed) Seconds *= StillTargetMultiplier;
	else if (Speed >= FastSpeed) Seconds *= FastTargetMultiplier;
	// 몸 일부만 보이면 알아보기 어렵다. 1/3만 보이면 PartialVisibilityMultiplier배.
	const float Fraction = FMath::Clamp(Record.VisibleFraction, 1.0f / 3.0f, 1.0f);
	Seconds *= FMath::GetMappedRangeValueClamped(FVector2f(1.0f / 3.0f, 1.0f), FVector2f(PartialVisibilityMultiplier, 1.0f), Fraction);
	Seconds *= FMath::Lerp(1.0f, FullAlertMultiplier, GetAlertLevel());
	// 놓친 위협이 추정 오차 안에서 다시 보이면 알아보는 데 오래 걸리지 않는다.
	if (Record.LastSeenTime >= 0.0 || Record.Source != EPDAIThreatInfoSource::Sight)
	{
		const float Error = FMath::Max(GetLocationError(Record), 200.0f);
		if (FVector::DistSquared(Target.GetActorLocation(), GetEstimatedLocation(Record)) <= FMath::Square(Error * 1.5f))
		{
			Seconds *= ReacquireMultiplier;
		}
	}
	return FMath::Max(0.01f, Seconds);
}

void UPDAIThreatMemoryComponent::SenseUpdate(const float DeltaSeconds)
{
	APawn* Observer = GetObserver();
	UWorld* World = GetWorld();
	if (!World || !IsValid(Observer)) return;
	const double Time = Now();
	const float Dt = FMath::Max(0.0f, DeltaSeconds);
	// 갱신 중에는 기록 참조를 들고 있으므로 사건 알림은 끝에서 한 번에 보낸다.
	TGuardValue<bool> DeferGuard(bDeferEvents, true);

	float MaxDistance, LoseDistance, HalfAngle;
	GetSightLimits(MaxDistance, LoseDistance, HalfAngle);
	FVector Eye;
	FRotator ViewRotation;
	Observer->GetActorEyesViewPoint(Eye, ViewRotation);
	const FVector ViewDirection = ViewRotation.Vector();
	const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(HalfAngle, 0.0f, 180.0f)));

	// 후보: 플레이어 몸, 엔진 시야가 지금 보고 있는 액터(좀비 등), 이미 기억하는 위협.
	TArray<AActor*, TInlineAllocator<16>> Candidates;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (const APlayerController* Player = It->Get(); Player && IsValid(Player->GetPawn())) Candidates.AddUnique(Player->GetPawn());
	}
	if (const AAIController* Controller = Cast<AAIController>(GetOwner()))
	{
		if (const UAIPerceptionComponent* Perception = Controller->GetAIPerceptionComponent())
		{
			TArray<AActor*> Perceived;
			Perception->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Perceived);
			for (AActor* Actor : Perceived) Candidates.AddUnique(Actor);
		}
	}
	for (const FPDAIThreatRecord& Record : Records)
	{
		if (AActor* Actor = Record.Actor.Get()) Candidates.AddUnique(Actor);
	}

	for (AActor* Target : Candidates)
	{
		if (!IsValid(Target) || Target == Observer) continue;
		if (IsDeadActor(*Target) || !IsHostile(Target))
		{
			if (FindMutable(Target)) Forget(Target);
			continue;
		}
		FPDAIThreatRecord* Existing = FindMutable(Target);
		const bool bWasSpotted = Existing && Existing->IsSpotted();
		const FVector TargetLocation = Target->GetActorLocation();
		const float Distance = FVector::Dist(Eye, TargetLocation);
		const FVector ToTarget = Distance > KINDA_SMALL_NUMBER ? (TargetLocation - Eye) / Distance : ViewDirection;
		const float Dot = FVector::DotProduct(ViewDirection, ToTarget);
		const bool bInRange = Distance <= (bWasSpotted ? LoseDistance : MaxDistance);
		const bool bInCone = Distance <= CloseAwarenessRadius || Dot >= CosHalfAngle;
		const float Fraction = bInRange && bInCone ? TraceVisibleFraction(*Observer, Eye, *Target, bWasSpotted) : 0.0f;

		if (Fraction <= 0.0f)
		{
			if (!Existing) continue;
			Existing->bInSight = false;
			Existing->VisibleFraction = 0.0f;
			if (Existing->IsSpotted())
			{
				Existing->State = EPDAIThreatState::Unseen;
				Existing->SpottedSince = -1.0;
				Existing->LastLostTime = Time;
				Existing->Awareness = PDAIThreatMemory::LostAwareness;
				Existing->KnownLocation = Existing->LastSeenLocation + Existing->LastSeenVelocity * LostPredictionSeconds;
				Existing->LocationError = Existing->LastSeenVelocity.Size() * LostPredictionSeconds * 0.5f;
				Existing->InfoTime = Time;
				Existing->Source = EPDAIThreatInfoSource::Sight;
				Broadcast(Target, EPDAIThreatEvent::Lost);
			}
			else
			{
				Existing->Awareness = FMath::Max(0.0f, Existing->Awareness - AwarenessDecayPerSecond * Dt);
			}
			continue;
		}

		FPDAIThreatRecord& Record = Existing ? *Existing : FindOrAdd(*Target);
		const bool bNewRecord = !Existing;
		Record.bInSight = true;
		Record.VisibleFraction = Fraction;
		Record.bIncapacitated = IsIncapacitated(*Target);
		if (!Record.IsSpotted())
		{
			const float AngleRatio = Distance <= CloseAwarenessRadius ? 1.0f
				: FMath::Clamp(FMath::Acos(FMath::Clamp(Dot, -1.0f, 1.0f)) / FMath::Max(FMath::DegreesToRadians(HalfAngle), KINDA_SMALL_NUMBER), 0.0f, 1.0f);
			const float Seconds = bInstantDetection ? 0.0f : GetDetectionSeconds(Record, *Target, Distance, AngleRatio);
			Record.Awareness = Seconds <= 0.0f ? 1.0f : FMath::Min(1.0f, Record.Awareness + Dt / Seconds);
			if (Record.Awareness >= 1.0f)
			{
				const bool bReacquire = Record.LastLostTime >= 0.0 && Time - Record.LastLostTime <= PDAIThreatMemory::ReacquireWindowSeconds;
				Record.State = EPDAIThreatState::Spotted;
				Record.SpottedSince = Time;
				if (bReacquire)
				{
					Record.ReacquireTimes.Add(Time);
					while (Record.ReacquireTimes.Num() > 5) Record.ReacquireTimes.RemoveAt(0);
				}
				UE_VLOG(GetOwner(), LogPDAIThreatMemory, Log, TEXT("Spotted %s at %.0f cm"), *GetNameSafe(Target), Distance);
				Broadcast(Target, EPDAIThreatEvent::Spotted);
			}
			else if (Record.Awareness >= SuspicionThreshold)
			{
				// 무언가 보인다. 위치는 대략 맞고, 인지가 찰수록 정확해진다.
				// 인지만 쌓이던(아직 알아채지 못한) 기록은 Suspected여도 처음 알아챈 것으로 친다.
			const bool bWasSuspected = Record.State == EPDAIThreatState::Suspected && Record.InfoTime >= 0.0;
				const float Error = (1.0f - Record.Awareness) * FMath::Max(Distance * 0.1f, 100.0f);
				if (Record.State != EPDAIThreatState::Unseen || bNewRecord || Error < GetLocationError(Record))
				{
					Record.State = EPDAIThreatState::Suspected;
					Record.KnownLocation = TargetLocation;
					Record.LocationError = Error;
					Record.InfoTime = Time;
					Record.Source = EPDAIThreatInfoSource::Sight;
				}
				if (!bWasSuspected && Record.State == EPDAIThreatState::Suspected) Broadcast(Target, EPDAIThreatEvent::Suspected);
			}
			else if (bNewRecord)
			{
				// 아직 아무것도 못 알아챘다. 인지만 쌓고, 판단에는 아직 보이지 않는다.
				Record.State = EPDAIThreatState::Suspected;
				Record.KnownLocation = TargetLocation;
				Record.LocationError = MaxLocationError;
				Record.InfoTime = -1.0;
			}
		}
		if (Record.IsSpotted())
		{
			Record.KnownLocation = TargetLocation;
			Record.LocationError = 0.0f;
			Record.InfoTime = Time;
			Record.Source = EPDAIThreatInfoSource::Sight;
			Record.LastSeenLocation = TargetLocation;
			Record.LastSeenVelocity = Target->GetVelocity();
			Record.LastSeenTime = Time;
		}
	}

	// 오래된 기억 정리, 피해 기억 감쇠.
	const float DamageDecay = DamageMemorySeconds > 0.0f ? FMath::Exp(-Dt / DamageMemorySeconds) : 0.0f;
	for (int32 Index = Records.Num() - 1; Index >= 0; --Index)
	{
		FPDAIThreatRecord& Record = Records[Index];
		AActor* Actor = Record.Actor.Get();
		Record.RecentDamage *= DamageDecay;
		const bool bUnnoticed = Record.State == EPDAIThreatState::Suspected && Record.InfoTime < 0.0 && !Record.bInSight && Record.Awareness <= 0.0f;
		const bool bStale = Record.InfoTime >= 0.0 && !Record.IsSpotted() && Time - Record.InfoTime > ForgetSeconds;
		if (!IsValid(Actor) || bUnnoticed || bStale)
		{
			const bool bNotify = IsValid(Actor) && Record.InfoTime >= 0.0;
			Records.RemoveAtSwap(Index);
			if (bNotify) Broadcast(Actor, EPDAIThreatEvent::Forgotten);
			continue;
		}
		Record.bIncapacitated = IsIncapacitated(*Actor);
		// 확정하지 못한 채 시야에서 사라진 '무언가'는 약한 단서로 남는다. 오차가 커지다 잊힌다.
		if (Record.State == EPDAIThreatState::Suspected && !Record.bInSight && Record.InfoTime >= 0.0)
		{
			Record.State = EPDAIThreatState::Unseen;
		}
	}
	bDeferEvents = false;
	FlushEvents();
}

FVector UPDAIThreatMemoryComponent::SampleWithin(const FVector& Center, const float Error) const
{
	if (Error <= 0.0f) return Center;
	const FVector2D Offset = FMath::RandPointInCircle(Error);
	return Center + FVector(Offset.X, Offset.Y, 0.0f);
}

bool UPDAIThreatMemoryComponent::MergeEstimate(FPDAIThreatRecord& Record, const FVector& Location, const float Error,
	const EPDAIThreatInfoSource Source)
{
	const double Time = Now();
	if (Record.IsSpotted()) return false;
	const float CurrentError = Record.InfoTime >= 0.0 ? GetLocationError(Record) : TNumericLimits<float>::Max();
	const bool bFresh = Record.InfoTime >= 0.0 && Time - Record.InfoTime <= PDAIThreatMemory::FreshInfoSeconds;
	// 방금 들어온 더 정확한 정보가 있으면 위치를 흔들지 않는다(같은 소리가 지각·메시지 두 경로로 오는 경우 포함).
	if (bFresh && CurrentError <= Error) return false;
	// 오래된 정보라도 지금 오차가 새 정보보다 훨씬 작으면(방금 본 자리) 새 정보 쪽으로 조금만 옮긴다.
	if (CurrentError < Error * 0.5f)
	{
		Record.KnownLocation = FMath::Lerp(Record.KnownLocation, Location, 0.25f);
		Record.LocationError = CurrentError;
	}
	else
	{
		Record.KnownLocation = Location;
		Record.LocationError = Error;
	}
	Record.InfoTime = Time;
	Record.Source = Source;
	if (Record.State == EPDAIThreatState::Suspected) Record.State = EPDAIThreatState::Unseen;
	return true;
}

void UPDAIThreatMemoryComponent::ReportHeardNoise(AActor* Instigator, const FVector& Location, const FName Tag)
{
	const APawn* Observer = GetObserver();
	if (!IsValid(Observer) || !IsValid(Instigator) || !IsHostile(Instigator) || IsDeadActor(*Instigator)) return;
	FPDAIThreatRecord& Record = FindOrAdd(*Instigator);
	if (Record.IsSpotted())
	{
		if (Tag == GunshotTag) Record.LastHostileActTime = Now();
		return;
	}
	const float Distance = FVector::Dist(Observer->GetActorLocation(), Location);
	const float* Ratio = NoiseErrorRatioByTag.Find(Tag);
	const float Error = FMath::Max(MinNoiseError, Distance * (Ratio ? *Ratio : DefaultNoiseErrorRatio));
	if (Record.InfoTime < 0.0) Record.Awareness = FMath::Max(Record.Awareness, PDAIThreatMemory::HeardAwareness);
	// 같은 쪽에서 소리가 반복되는지 판단에 쓴다(위치 병합 여부와 관계없이 들은 것은 센다).
	if (Record.HeardTimes.Num() >= 6) Record.HeardTimes.RemoveAt(0);
	Record.HeardTimes.Add(Now());
	Record.LastNoiseTag = Tag;
	if (MergeEstimate(Record, SampleWithin(Location, Error), Error, EPDAIThreatInfoSource::Hearing))
	{
		UE_VLOG_LOCATION(GetOwner(), LogPDAIThreatMemory, Log, Record.KnownLocation, Error, FColor::Yellow,
			TEXT("Heard %s (%s)"), *GetNameSafe(Instigator), *Tag.ToString());
		Broadcast(Instigator, EPDAIThreatEvent::Heard);
	}
}

void UPDAIThreatMemoryComponent::ReceiveShot(APawn& Shooter, const FVector& ShotStart, const FVector& Impact, const float SpreadTan)
{
	const APawn* Observer = GetObserver();
	if (!IsValid(Observer) || !IsHostile(&Shooter)) return;
	const FVector Location = Observer->GetActorLocation();
	const bool bNearMiss = NearMissRadius > 0.0f && PDAIShotReconstruction::IsNearShot(Location, ShotStart, Impact, NearMissRadius, SpreadTan);
	if (bNearMiss)
	{
		FPDAIThreatRecord& Record = FindOrAdd(Shooter);
		const double Time = Now();
		Record.LastHostileActTime = Time;
		if (!Record.IsSpotted())
		{
			// 탄이 날아온 방향은 알지만 쏜 자리까지는 정확히 모른다.
			const float Distance = FVector::Dist(Location, ShotStart);
			const float Error = FMath::Max(MinDamageError, Distance * DamageErrorRatio);
			Record.Awareness = FMath::Max(Record.Awareness, PDAIThreatMemory::HeardAwareness);
			MergeEstimate(Record, SampleWithin(ShotStart, Error), Error, EPDAIThreatInfoSource::NearMiss);
		}
		Broadcast(&Shooter, EPDAIThreatEvent::NearMiss);
		return;
	}
	if (FVector::DistSquared(Location, ShotStart) <= FMath::Square(GunshotHearingDistance))
	{
		ReportHeardNoise(&Shooter, ShotStart, GunshotTag);
	}
}

void UPDAIThreatMemoryComponent::ReportDamage(AActor* Attacker, const float Damage)
{
	const APawn* Observer = GetObserver();
	if (!IsValid(Observer) || !IsValid(Attacker) || !IsHostile(Attacker) || IsDeadActor(*Attacker)) return;
	FPDAIThreatRecord& Record = FindOrAdd(*Attacker);
	const double Time = Now();
	Record.LastHostileActTime = Time;
	Record.LastDamageTime = Time;
	Record.RecentDamage += FMath::Max(0.0f, Damage);
	if (!Record.IsSpotted())
	{
		const float Distance = FVector::Dist(Observer->GetActorLocation(), Attacker->GetActorLocation());
		const float Error = FMath::Max(MinDamageError, Distance * DamageErrorRatio);
		Record.Awareness = FMath::Max(Record.Awareness, PDAIThreatMemory::HeardAwareness);
		MergeEstimate(Record, SampleWithin(Attacker->GetActorLocation(), Error), Error, EPDAIThreatInfoSource::Damage);
	}
	Broadcast(Attacker, EPDAIThreatEvent::Damaged);
}

void UPDAIThreatMemoryComponent::ReportFromAlly(AActor* Target, const FVector& Location, const float Error)
{
	if (!IsValid(Target) || !IsHostile(Target) || IsDeadActor(*Target)) return;
	FPDAIThreatRecord& Record = FindOrAdd(*Target);
	if (Record.IsSpotted()) return;
	const float SafeError = FMath::Max(MinNoiseError, Error);
	if (Record.InfoTime < 0.0) Record.Awareness = FMath::Max(Record.Awareness, PDAIThreatMemory::HeardAwareness);
	if (MergeEstimate(Record, SampleWithin(Location, SafeError), SafeError, EPDAIThreatInfoSource::Ally))
	{
		Broadcast(Target, EPDAIThreatEvent::AllyReport);
	}
}

void UPDAIThreatMemoryComponent::RememberSighting(AActor& Target)
{
	FPDAIThreatRecord& Record = FindOrAdd(Target);
	const double Time = Now();
	Record.KnownLocation = Target.GetActorLocation();
	Record.LocationError = 0.0f;
	Record.InfoTime = Time;
	Record.Source = EPDAIThreatInfoSource::Sight;
	Record.LastSeenLocation = Record.KnownLocation;
	Record.LastSeenVelocity = Target.GetVelocity();
	Record.LastSeenTime = Time;
	if (Record.State == EPDAIThreatState::Suspected) Record.State = EPDAIThreatState::Unseen;
}

void UPDAIThreatMemoryComponent::MarkSearched(const AActor* Target)
{
	FPDAIThreatRecord* Record = FindMutable(Target);
	if (!Record || Record->IsSpotted()) return;
	// 확인한 자리에는 없었다. 오차를 최대로 키우고 정보를 잊기 직전으로 돌려, 다른 단서가 없으면 곧 잊게 한다.
	// 오차만으로는 신뢰도가 0이 되지 않으므로(ErrorConfidenceWeight) 경과 시간 쪽을 충분히 당긴다.
	Record->LocationError = MaxLocationError;
	Record->InfoTime = Now() - ForgetSeconds * 0.9;
}

void UPDAIThreatMemoryComponent::Forget(const AActor* Target)
{
	const int32 Index = Records.IndexOfByPredicate([Target](const FPDAIThreatRecord& Record) { return Record.Actor.Get() == Target; });
	if (Index == INDEX_NONE) return;
	const bool bNotify = Records[Index].InfoTime >= 0.0;
	Records.RemoveAtSwap(Index);
	if (bNotify) Broadcast(const_cast<AActor*>(Target), EPDAIThreatEvent::Forgotten);
}

void UPDAIThreatMemoryComponent::ForgetAll()
{
	Records.Reset();
}

void UPDAIThreatMemoryComponent::GetSpottedActors(TArray<AActor*>& OutActors) const
{
	OutActors.Reset();
	for (const FPDAIThreatRecord& Record : Records)
	{
		if (Record.IsSpotted() && Record.Actor.IsValid()) OutActors.Add(Record.Actor.Get());
	}
}

FVector UPDAIThreatMemoryComponent::GetEstimatedLocation(const FPDAIThreatRecord& Record) const
{
	if (Record.IsSpotted())
	{
		if (const AActor* Actor = Record.Actor.Get()) return Actor->GetActorLocation();
	}
	return Record.KnownLocation;
}

float UPDAIThreatMemoryComponent::GetLocationError(const FPDAIThreatRecord& Record) const
{
	if (Record.IsSpotted()) return 0.0f;
	if (Record.InfoTime < 0.0) return MaxLocationError;
	const float Age = static_cast<float>(FMath::Max(0.0, Now() - Record.InfoTime));
	return FMath::Min(MaxLocationError, Record.LocationError + Age * UnseenErrorGrowthSpeed);
}

float UPDAIThreatMemoryComponent::GetConfidence(const FPDAIThreatRecord& Record) const
{
	if (Record.IsSpotted()) return 1.0f;
	if (Record.InfoTime < 0.0) return 0.0f;
	const float Age = static_cast<float>(FMath::Max(0.0, Now() - Record.InfoTime));
	const float ErrorPart = 1.0f - GetLocationError(Record) / FMath::Max(MaxLocationError, 1.0f);
	const float AgePart = 1.0f - Age / FMath::Max(ForgetSeconds, 1.0f);
	// 오차가 최대여도 신뢰도를 0으로 만들지 않는다(오차는 수십 초 안에 최대에 닿는다). 잊는 것은 경과 시간이 정한다.
	const float ErrorWeight = FMath::Clamp(ErrorConfidenceWeight, 0.0f, 1.0f);
	return FMath::Clamp(AgePart * (1.0f - ErrorWeight + ErrorWeight * ErrorPart), 0.0f, 1.0f);
}

FVector UPDAIThreatMemoryComponent::GetLastSeenLocation(const AActor* Target) const
{
	const FPDAIThreatRecord* Record = Find(Target);
	if (!Record) return Target ? Target->GetActorLocation() : FVector::ZeroVector;
	return Record->LastSeenTime >= 0.0 ? Record->LastSeenLocation : Record->KnownLocation;
}

float UPDAIThreatMemoryComponent::GetAlertLevel() const
{
	const double Time = Now();
	float Level = 0.0f;
	for (const FPDAIThreatRecord& Record : Records)
	{
		if (Record.IsSpotted()) return 1.0f;
		if (Record.InfoTime < 0.0) continue;
		// 나를 쏜 위협은 25초에 걸쳐, 다른 정보는 30초에 걸쳐 경계가 풀린다.
		if (Record.LastHostileActTime >= 0.0)
		{
			Level = FMath::Max(Level, 1.0f - static_cast<float>(Time - Record.LastHostileActTime) / 25.0f);
		}
		const float InfoAge = static_cast<float>(Time - Record.InfoTime);
		const float Base = Record.State == EPDAIThreatState::Suspected ? 0.4f : 0.7f;
		Level = FMath::Max(Level, Base * (1.0f - InfoAge / 30.0f));
	}
	return FMath::Clamp(Level, 0.0f, 1.0f);
}

int32 UPDAIThreatMemoryComponent::CountRecentReacquires(const FPDAIThreatRecord& Record, const float WindowSeconds) const
{
	const double Since = Now() - WindowSeconds;
	int32 Count = 0;
	for (const double Time : Record.ReacquireTimes)
	{
		if (Time >= Since) ++Count;
	}
	return Count;
}

int32 UPDAIThreatMemoryComponent::CountRecentHeard(const FPDAIThreatRecord& Record, const float WindowSeconds) const
{
	const double Since = Now() - WindowSeconds;
	int32 Count = 0;
	for (const double Time : Record.HeardTimes)
	{
		if (Time >= Since) ++Count;
	}
	return Count;
}

AActor* UPDAIThreatMemoryComponent::SelectNearest(const AActor& Observer, const TArray<AActor*>& Candidates,
	TFunctionRef<bool(AActor*)> IsEligible, const bool bAllowIncapacitated)
{
	AActor* BestActive = nullptr;
	AActor* BestDowned = nullptr;
	float ActiveDistance = TNumericLimits<float>::Max();
	float DownedDistance = TNumericLimits<float>::Max();
	for (AActor* Candidate : Candidates)
	{
		if (!IsValid(Candidate) || !IsEligible(Candidate) || IsDeadActor(*Candidate)) continue;
		const float Distance = FVector::DistSquared(Observer.GetActorLocation(), Candidate->GetActorLocation());
		if (IsIncapacitated(*Candidate))
		{
			if (bAllowIncapacitated && Distance < DownedDistance) { BestDowned = Candidate; DownedDistance = Distance; }
		}
		else if (Distance < ActiveDistance)
		{
			BestActive = Candidate;
			ActiveDistance = Distance;
		}
	}
	return BestActive ? BestActive : BestDowned;
}

void UPDAIThreatMemoryComponent::Broadcast(AActor* Threat, const EPDAIThreatEvent Event)
{
	if (bDeferEvents)
	{
		PendingEvents.Emplace(Threat, Event);
		return;
	}
	OnThreatEvent.Broadcast(Threat, Event);
}

void UPDAIThreatMemoryComponent::FlushEvents()
{
	TArray<TPair<TWeakObjectPtr<AActor>, EPDAIThreatEvent>> Events = MoveTemp(PendingEvents);
	PendingEvents.Reset();
	for (const TPair<TWeakObjectPtr<AActor>, EPDAIThreatEvent>& Event : Events)
	{
		OnThreatEvent.Broadcast(Event.Key.Get(), Event.Value);
	}
}
