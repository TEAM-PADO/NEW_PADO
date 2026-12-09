#include "PDHunterTrapComponent.h"

#include "PDHunter.h"
#include "PDHunterCombatComponent.h"
#include "PDHunterTrap.h"
#include "AIController.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryManager.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "UObject/ConstructorHelpers.h"

UPDHunterTrapComponent::UPDHunterTrapComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	TrapClass = APDHunterTrap::StaticClass();
	static ConstructorHelpers::FObjectFinder<UEnvQuery> Query(TEXT("/Game/PADO/AI/EQS/EQS_HunterTrap.EQS_HunterTrap"));
	TrapQuery = Query.Object;
	static ConstructorHelpers::FObjectFinder<USoundBase> ThrowAudio(
		TEXT("/Game/PADO/Audio/Hunter/SW_HunterTrap_Throw.SW_HunterTrap_Throw"));
	ThrowSound = ThrowAudio.Object;
}

void UPDHunterTrapComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner()->HasAuthority()) ClearTraps();
	Super::EndPlay(EndPlayReason);
}

void UPDHunterTrapComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UPDHunterTrapComponent, ThrowStartServerTime);
}

void UPDHunterTrapComponent::UpdateThrow(AActor* Target)
{
	if (!GetOwner()->HasAuthority()) return;
	const float Now = GetWorld()->GetTimeSeconds();
	if (IsThrowing())
	{
		if (!Target) { EndThrow(); return; }
		// 실제로 생성해 놓은 시점부터 쿨타임을 센다. 생성에 실패하면 투척으로 세지 않는다.
		if (!bReleased && Now >= ThrowStartServerTime + ReleaseSeconds)
		{
			bReleased = true;
			if (ReleaseTrap()) NextThrowTime = Now + ThrowCooldown;
		}
		if (Now >= ThrowStartServerTime + ThrowSeconds) EndThrow();
		return;
	}
	if (!Target) { CancelQuery(); return; }
	if (QueryTarget.Get() != Target) CancelQuery();
	if (NextThrowTime <= 0.0f) NextThrowTime = Now + FirstThrowDelay;
	const APDHunter* Hunter = CastChecked<APDHunter>(GetOwner());
	const int32 Limit = GetTrapLimit();
	// 상한에서는 교체할 미발동 활성 덫이 있을 때만 던진다(놓는 순간 다시 확인한다).
	// 상한·후보 없음이면 보류하고 다음 판단에서 다시 본다. 이미 시작한 고정 사격과 덫 반응 사격은 먼저 마친다.
	if (Now < NextThrowTime || Limit == INDEX_NONE || (CountTraps() >= Limit && !FindReplaceableTrap())
		|| !Hunter->GetCombatComponent()->CanPauseForThrow()) { CancelQuery(); return; }
	if (QueryID != INDEX_NONE) return;
	if (QueryLocations.IsEmpty())
	{
		if (!TrapQuery || Now < NextQueryTime) return;
		NextQueryTime = Now + QueryRetrySeconds;
		QueryTarget = Target;
		QueryID = FEnvQueryRequest(TrapQuery, GetOwner())
			.SetFloatParam(TEXT("TrapMinRadius"), MinThrowDistance)
			.SetFloatParam(TEXT("TrapMaxRadius"), MaxThrowDistance)
			.Execute(EEnvQueryRunMode::AllMatching, this, &ThisClass::OnQueryFinished);
		return;
	}
	const bool bFound = FindThrowGoal(*Target, ThrowGoal);
	QueryLocations.Reset();
	if (!bFound) return;

	// 다른 공격은 멈춘다. 탄창·재장전·후딜 시각은 공격 컴포넌트가 유지하므로 투척 뒤 기존 규칙으로 재개한다.
	Hunter->GetCombatComponent()->StopAttack();
	if (AAIController* AI = Cast<AAIController>(Hunter->GetController()))
	{
		AI->StopMovement();
		AI->SetFocalPoint(ThrowGoal);
	}
	bReleased = false;
	ThrowStartServerTime = Now;
	PlayThrowSound();
	GetOwner()->ForceNetUpdate();
}

void UPDHunterTrapComponent::OnRep_ThrowStartServerTime(const float PreviousThrowStartServerTime)
{
	// 0 → 시작 시각, 또는 한 번의 복제 사이에 새 투척으로 바뀐 경우만 소리를 낸다. 종료(0)는 무시한다.
	if (ThrowStartServerTime > 0.0f && ThrowStartServerTime != PreviousThrowStartServerTime) PlayThrowSound();
}

void UPDHunterTrapComponent::PlayThrowSound()
{
	if (!ThrowSound || GetNetMode() == NM_DedicatedServer) return;
	USoundAttenuation* Attenuation = ThrowSoundAttenuation;
	if (!Attenuation)
	{
		if (!DefaultThrowSoundAttenuation)
		{
			DefaultThrowSoundAttenuation = NewObject<USoundAttenuation>(this);
			FSoundAttenuationSettings& Settings = DefaultThrowSoundAttenuation->Attenuation;
			Settings.bAttenuate = true;
			Settings.bSpatialize = true;
			Settings.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
			Settings.AttenuationShape = EAttenuationShape::Sphere;
			Settings.AttenuationShapeExtents = FVector(FMath::Max(0.0f, ThrowSoundInnerRadius), 0.0f, 0.0f);
			Settings.FalloffDistance = FMath::Max(1.0f, ThrowSoundFalloffDistance);
		}
		Attenuation = DefaultThrowSoundAttenuation;
	}
	UGameplayStatics::PlaySoundAtLocation(this, ThrowSound, GetThrowStart(), FRotator::ZeroRotator,
		1.0f, 1.0f, 0.0f, Attenuation);
}

void UPDHunterTrapComponent::EndThrow()
{
	if (!IsThrowing()) return;
	ThrowStartServerTime = 0.0f;
	// 완료·취소 모두 손이 무기 자세로 돌아오는 시간을 둔다. 종료 시각은 여기서 한 번만 정한다.
	WeaponReturnEndTime = GetWorld()->GetTimeSeconds() + WeaponReturnSeconds;
	GetOwner()->ForceNetUpdate();
}

bool UPDHunterTrapComponent::IsWeaponReturning() const
{
	const UWorld* World = GetWorld();
	return World && World->GetTimeSeconds() < WeaponReturnEndTime;
}

FVector UPDHunterTrapComponent::GetThrowStart() const
{
	return GetOwner()->GetActorLocation() + FVector::UpVector * ThrowHeight;
}

bool UPDHunterTrapComponent::ReleaseTrap()
{
	// 고른 후보만 놓는 순간의 손 위치에서 다시 확인한다. 그사이 막혔거나 플레이어·덫이 가까워졌으면 던지지 않는다.
	FVector Velocity;
	if (!CanThrowTo(ThrowGoal, GetPlayerFeet(), Velocity)) return false;
	// 상한이면 교체할 덫을 놓는 순간 다시 고른다. 그사이 모두 발동했거나 사라졌으면 던지지 않는다.
	const int32 Limit = GetTrapLimit();
	if (Limit == INDEX_NONE) return false;
	APDHunterTrap* Replaced = nullptr;
	if (CountTraps() >= Limit)
	{
		Replaced = FindReplaceableTrap();
		if (!Replaced) return false;
	}
	APDHunter* Hunter = CastChecked<APDHunter>(GetOwner());
	const FTransform Start(GetThrowStart());
	APDHunterTrap* Trap = GetWorld()->SpawnActorDeferred<APDHunterTrap>(TrapClass, Start, Hunter, Hunter,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	// 새 덫 생성에 실패하면 기존 덫은 그대로 둔다.
	if (!Trap) return false;
	UGameplayStatics::FinishSpawningActor(Trap, Start);
	Trap->Launch(Velocity);
	// 새 덫이 나간 뒤에 가장 오래된 미발동 덫을 제거한다. 제거는 다른 덫 제거와 같은 경로(EndPlay)로 복제·정리된다.
	if (Replaced) Replaced->Destroy();
	Traps.Add(Trap);
	Hunter->PlayVoice(EPDHunterVoice::TrapThrow);
	return true;
}

int32 UPDHunterTrapComponent::GetTrapLimit() const
{
	const int32 PlayerIndex = CastChecked<APDHunter>(GetOwner())->GetStartingPlayerCount() - 1;
	return MaxTrapsByStartingPlayerCount.IsValidIndex(PlayerIndex) ? MaxTrapsByStartingPlayerCount[PlayerIndex] : INDEX_NONE;
}

APDHunterTrap* UPDHunterTrapComponent::FindReplaceableTrap() const
{
	// Traps는 생성 순서다. 활성 상태(Armed)는 아직 아무도 붙잡지 않은 덫이다.
	// 비행·활성화 대기·속박(Triggered) 중인 덫은 교체하지 않는다. 덫 반응 사격 요청은 속박 중인 덫에만 있으므로 겹치지 않는다.
	for (const TWeakObjectPtr<APDHunterTrap>& Trap : Traps)
	{
		if (Trap.IsValid() && Trap->GetTrapState() == EPDHunterTrapState::Armed && !Trap->GetCapturedPlayer()) return Trap.Get();
	}
	return nullptr;
}

int32 UPDHunterTrapComponent::CountTraps()
{
	// 제거된 덫(파괴·발동 종료·착지 불가)은 자리를 비운다.
	Traps.RemoveAll([](const TWeakObjectPtr<APDHunterTrap>& Trap) { return !Trap.IsValid(); });
	return Traps.Num();
}

void UPDHunterTrapComponent::ClearTraps()
{
	CancelQuery();
	for (const TWeakObjectPtr<APDHunterTrap>& Trap : Traps)
	{
		if (Trap.IsValid()) Trap->Destroy();
	}
	Traps.Reset();
	DroppedTraps.Reset();
	NextThrowTime = 0.0f;
	NextQueryTime = 0.0f;
	ConsecutiveLandingFailures = 0;
	FailedSpots.Reset();
	if (IsThrowing()) EndThrow();
	// 사망·귀환·레이드 종료로 전부 정리하면 복귀 대기도 남기지 않는다.
	WeaponReturnEndTime = 0.0f;
}

void UPDHunterTrapComponent::NotifyTrapLanded(const APDHunterTrap& Trap, const bool bLanded, const FVector& Location)
{
	// 발밑 덫은 투척 재시도(쿨타임 반환·실패 지점)와 무관하다.
	const int32 Removed = DroppedTraps.RemoveAll([&Trap](const TWeakObjectPtr<APDHunterTrap>& Dropped) { return Dropped.Get() == &Trap; });
	DroppedTraps.RemoveAll([](const TWeakObjectPtr<APDHunterTrap>& Dropped) { return !Dropped.IsValid(); });
	if (Removed > 0) return;
	NotifyTrapLanded(bLanded, Location);
}

bool UPDHunterTrapComponent::DropTrapAtFeet()
{
	if (!GetOwner()->HasAuthority() || !TrapClass) return false;
	APDHunter* Hunter = CastChecked<APDHunter>(GetOwner());
	const int32 Limit = GetTrapLimit();
	if (Limit == INDEX_NONE) return false;
	const FVector Feet = Hunter->GetNavAgentLocation();
	// 이미 놓인 덫과 겹치게 놓지 않는다.
	CountTraps();
	for (const TWeakObjectPtr<APDHunterTrap>& Trap : Traps)
	{
		if (FVector::DistSquared2D(Trap->GetActorLocation(), Feet) < FMath::Square(DropMinSpacing)) return false;
	}
	APDHunterTrap* Replaced = nullptr;
	if (Traps.Num() >= Limit)
	{
		Replaced = FindReplaceableTrap();
		if (!Replaced) return false;
	}
	// 캡슐 중심에서 바로 아래로 떨어뜨린다. 착지 판정·활성화는 던진 덫과 같은 경로다(사냥꾼은 그동안 계속 이동).
	const FTransform Start(Hunter->GetActorLocation());
	APDHunterTrap* Trap = GetWorld()->SpawnActorDeferred<APDHunterTrap>(TrapClass, Start, Hunter, Hunter,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Trap) return false;
	UGameplayStatics::FinishSpawningActor(Trap, Start);
	Trap->Launch(FVector(0.0f, 0.0f, -DropSpeed));
	if (Replaced) Replaced->Destroy();
	Traps.Add(Trap);
	DroppedTraps.Add(Trap);
	return true;
}

void UPDHunterTrapComponent::NotifyTrapLanded(const bool bLanded, const FVector& Location)
{
	if (!GetOwner()->HasAuthority()) return;
	if (bLanded)
	{
		ConsecutiveLandingFailures = 0;
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	FailedSpots.RemoveAll([Now](const FFailedSpot& Spot) { return Spot.ExpireTime <= Now; });
	FailedSpots.Add({Location, Now + FailedSpotSeconds});
	// 연속 실패가 상한을 넘으면 놓을 때 정한 보통 쿨타임을 그대로 둔다(덫만 계속 던지지 않는다).
	if (++ConsecutiveLandingFailures > MaxLandingFailRetries) return;
	// 아직 첫 투척 전(0)이거나 이미 더 이른 시각이면 그대로 둔다.
	if (NextThrowTime > Now + LandingFailRetrySeconds) NextThrowTime = Now + LandingFailRetrySeconds;
}

bool UPDHunterTrapComponent::IsNearFailedSpot(const FVector& Location) const
{
	const float Now = GetWorld()->GetTimeSeconds();
	return FailedSpots.ContainsByPredicate([this, Now, &Location](const FFailedSpot& Spot)
		{ return Spot.ExpireTime > Now && FVector::Dist(Spot.Location, Location) < FailedSpotRadius; });
}

TArray<FVector> UPDHunterTrapComponent::GetPlayerFeet() const
{
	TArray<FVector> PlayerFeet;
	if (const AGameStateBase* GameState = GetWorld()->GetGameState())
	{
		for (const APlayerState* PlayerState : GameState->PlayerArray)
		{
			if (const APawn* Pawn = PlayerState ? PlayerState->GetPawn() : nullptr) PlayerFeet.Add(Pawn->GetNavAgentLocation());
		}
	}
	return PlayerFeet;
}

bool UPDHunterTrapComponent::CanThrowTo(const FVector& Goal, const TArray<FVector>& PlayerFeet, FVector& OutVelocity) const
{
	const float Distance = FVector::Dist(GetOwner()->GetActorLocation(), Goal);
	if (Distance < MinThrowDistance || Distance > MaxThrowDistance) return false;
	auto IsTooClose = [this, &Goal](const FVector& Other) { return FVector::Dist(Goal, Other) < MinSpacing; };
	if (PlayerFeet.ContainsByPredicate(IsTooClose)) return false;
	if (Traps.ContainsByPredicate([&IsTooClose](const TWeakObjectPtr<APDHunterTrap>& Trap)
		{ return Trap.IsValid() && IsTooClose(Trap->GetActorLocation()); })) return false;

	const FVector Start = GetThrowStart();
	if (!UGameplayStatics::SuggestProjectileVelocity_CustomArc(this, OutVelocity, Start, Goal, 0.0f, ThrowArc)) return false;
	// 덫 비행 충돌과 같은 대상(바닥·벽)만 본다. 사냥꾼과 든 무기는 덫도 무시한다.
	FPredictProjectilePathParams Params(20.0f, Start, OutVelocity, 3.0f, UEngineTypes::ConvertToObjectType(ECC_WorldStatic));
	Params.ObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_WorldDynamic));
	TArray<AActor*> Ignored;
	APDHunterTrap::GetThrowerIgnoredActors(GetOwner(), Ignored);
	Params.ActorsToIgnore.Append(Ignored);
	FPredictProjectilePathResult Result;
	// 도중에 막히지 않고 후보 근처에 닿아야 경로가 열린 것이다.
	if (!UGameplayStatics::PredictProjectilePath(this, Params, Result)
		|| FVector::Dist(Result.HitResult.ImpactPoint, Goal) > 100.0f) return false;
	// 예상 착지점도 실제 착지와 같은 판정(경사·지지면·설치 표면)을 통과해야 한다. 예측의 충돌 결과를 그대로 쓴다.
	const APDHunterTrap* TrapDefaults = TrapClass ? TrapClass->GetDefaultObject<APDHunterTrap>() : nullptr;
	FTransform Landing;
	return TrapDefaults
		&& TrapDefaults->ValidateLanding(*GetWorld(), Result.HitResult, Ignored, Landing) == EPDHunterTrapLandingResult::Valid;
}

bool UPDHunterTrapComponent::FindThrowGoal(const AActor& Target, FVector& OutGoal) const
{
	const APDHunter* Hunter = CastChecked<APDHunter>(GetOwner());
	const TArray<FVector> PlayerFeet = GetPlayerFeet();
	// 표적의 횡이동(사냥꾼을 잇는 방향에 수직인 속도) 방향으로 약 2m 앞. 거의 서 있으면 1순위를 쓰지 않는다.
	const FVector ToTarget = (Target.GetActorLocation() - Hunter->GetActorLocation()).GetSafeNormal2D();
	FVector Lateral = Target.GetVelocity();
	Lateral = (Lateral - ToTarget * FVector::DotProduct(Lateral, ToTarget)).GetSafeNormal2D();
	const bool bHasLead = !Lateral.IsNearlyZero() && Target.GetVelocity().Size2D() > 50.0f;
	const FVector Lead = Target.GetActorLocation() + Lateral * LeadDistance;

	struct FCandidate { FVector Location; int32 Priority; double Distance; };
	TArray<FCandidate> Candidates;
	for (const FVector& Location : QueryLocations)
	{
		// 최근 착지에 실패한 곳 주변은 잠시 고르지 않는다.
		if (IsNearFailedSpot(Location)) continue;
		const float LeadDistanceToCandidate = FVector::Dist2D(Location, Lead);
		if (bHasLead && LeadDistanceToCandidate <= LeadRadius)
		{
			Candidates.Add({Location, 0, LeadDistanceToCandidate});
			continue;
		}
		const bool bNearPlayer = PlayerFeet.ContainsByPredicate([this, &Location](const FVector& Feet)
			{ return FVector::Dist(Location, Feet) <= NearPlayerRadius; });
		Candidates.Add({Location, bNearPlayer ? 1 : 2, FVector::Dist(Location, Target.GetActorLocation())});
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B)
		{ return A.Priority != B.Priority ? A.Priority < B.Priority : A.Distance < B.Distance; });

	// 우선순위가 높은 후보부터 첫 성공까지만 검사한다.
	FVector Velocity;
	for (const FCandidate& Candidate : Candidates)
	{
		if (!CanThrowTo(Candidate.Location, PlayerFeet, Velocity)) continue;
		OutGoal = Candidate.Location;
		return true;
	}
	return false;
}

void UPDHunterTrapComponent::CancelQuery()
{
	const int32 PreviousID = QueryID;
	QueryID = INDEX_NONE;
	QueryTarget.Reset();
	QueryLocations.Reset();
	if (PreviousID != INDEX_NONE)
		if (UEnvQueryManager* Manager = UEnvQueryManager::GetCurrent(GetWorld())) Manager->AbortQuery(PreviousID);
}

void UPDHunterTrapComponent::OnQueryFinished(TSharedPtr<FEnvQueryResult> Result)
{
	if (!Result.IsValid() || Result->QueryID != QueryID) return;
	QueryID = INDEX_NONE;
	if (Result->IsSuccessful() && QueryTarget.IsValid()) Result->GetAllAsLocations(QueryLocations);
}
