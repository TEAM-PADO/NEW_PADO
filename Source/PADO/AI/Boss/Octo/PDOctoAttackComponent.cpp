#include "PDOctoAttackComponent.h"

#include "PDOcto.h"
#include "PDOctoAIController.h"
#include "PDOctoConfigData.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Component/PDKnockbackComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Character/PDCharacterBase.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Net/UnrealNetwork.h"
#include "PDOctoFX.h"
#include "TimerManager.h"

namespace PDOctoAttack
{
	constexpr float AnimBlendInSeconds = 0.1f;
	/** 연타에서 이전 동작의 팔로스루와 다음 동작이 섞이는 시간. */
	constexpr float ChainBlendInSeconds = 0.2f;
	constexpr float AnimBlendOutSeconds = 0.25f;
	/** 0초 구간도 다음 프레임 타이머로 처리한다(같은 호출 안에서 단계가 연쇄되지 않게). */
	constexpr float MinTimerSeconds = 0.001f;
}

UPDOctoAttackComponent::UPDOctoAttackComponent()
{
	// 몸 회전만 Tick에서 한다. 공격 중(서버)에만 켠다.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

APDOcto* UPDOctoAttackComponent::GetOcto() const
{
	return Cast<APDOcto>(GetOwner());
}

const UPDOctoConfigData& UPDOctoAttackComponent::GetConfig() const
{
	const APDOcto* Octo = GetOcto();
	return Octo ? Octo->GetConfig() : *GetDefault<UPDOctoConfigData>();
}

float UPDOctoAttackComponent::GetServerTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? static_cast<float>(GameState->GetServerWorldTimeSeconds()) : (World ? World->GetTimeSeconds() : 0.0f);
}

// ---------------------------------------------------------------------------
// 시작·진행·취소 (서버)

bool UPDOctoAttackComponent::CanStartMelee(const AActor* Target) const
{
	const APDOcto* Octo = GetOcto();
	const UWorld* World = GetWorld();
	if (!Octo || !World || !Octo->HasAuthority() || IsAttacking() || !Octo->IsAlive() || !IsValid(Target)
		|| World->GetTimeSeconds() < NextMeleeTime)
	{
		return false;
	}
	const UPDOctoConfigData& Config = GetConfig();
	return Octo->GetSurfaceDistance2D(*Target) <= Config.MeleeStartRange && OverlapsVertically(*Target, Config.MeleeHeightTolerance);
}

bool UPDOctoAttackComponent::StartMelee(AActor* Target)
{
	// 돌진 정상 종료 뒤 예약된 연계가 있으면 그 대상에게 연계 근접을 시작한다(일반 근접 재사용 대기·시작 거리 무시).
	AActor* Combo = PendingComboTarget.Get();
	const UWorld* World = GetWorld();
	const bool bComboValid = Combo && World && World->GetTimeSeconds() <= PendingComboExpireTime;
	PendingComboTarget.Reset();
	if (bComboValid && BeginMelee(Combo, true)) return true;
	return CanStartMelee(Target) && BeginMelee(Target, false);
}

bool UPDOctoAttackComponent::BeginMelee(AActor* Target, const bool bCombo)
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->HasAuthority() || IsAttacking() || !Octo->IsAlive() || !IsEligibleTarget(Target)) return false;
	const UPDOctoConfigData& Config = GetConfig();
	// 1타는 직전 공격의 2타와, 2타는 1타와 다른 동작을 고른다(후보가 하나면 같은 동작).
	const int32 First = PickNormalAnim(LastNormalAnim);
	const int32 Second = PickNormalAnim(First);
	State.FirstAnim = static_cast<uint8>(FMath::Max(0, First));
	State.SecondAnim = static_cast<uint8>(FMath::Max(0, Second));
	LastNormalAnim = Second;
	State.bCombo = bCombo;
	BeginAttack(EPDOctoAttackType::Melee, Target,
		bCombo ? Config.MeleeComboWindupSeconds : Config.MeleeWindupSeconds,
		bCombo ? Config.MeleeComboLockSeconds : Config.MeleeLockSeconds);
	return true;
}

void UPDOctoAttackComponent::BeginAttack(const EPDOctoAttackType Type, AActor* Target, const float WindupSeconds, const float LockSeconds)
{
	APDOcto* Octo = GetOcto();
	FVector Direction = (Target->GetActorLocation() - Octo->GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero()) Direction = Octo->GetActorForwardVector().GetSafeNormal2D();

	AttackTarget = Target;
	LastResult = EPDOctoAttackResult::None;
	StrikeHits.Reset();
	State.Type = Type;
	State.LockedDirection = Direction;
	State.bLocked = false;
	State.ChargeEnd = EPDOctoChargeEnd::None;
	State.LeapEnd = EPDOctoLeapEnd::None;
	++State.AttackId;

	if (UCharacterMovementComponent* Movement = Octo->GetCharacterMovement()) Movement->StopMovementImmediately();
	BeginRotationControl();
	SetComponentTickEnabled(true);
	SetPhase(EPDOctoAttackPhase::Windup, 0);

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase, FMath::Max(WindupSeconds, PDOctoAttack::MinTimerSeconds), false);
	// 전조 끝 이후의 고정 시각은 전조가 끝나는 순간 고정으로 본다(AdvancePhase).
	if (LockSeconds < WindupSeconds)
	{
		Timers.SetTimer(LockTimer, this, &ThisClass::LockTarget, FMath::Max(LockSeconds, PDOctoAttack::MinTimerSeconds), false);
	}
}

void UPDOctoAttackComponent::LockTarget()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(LockTimer);
	if (State.Phase != EPDOctoAttackPhase::Windup || State.bLocked) return;
	const APDOcto* Octo = GetOcto();
	if (!Octo) return;
	const AActor* Target = AttackTarget.Get();
	// 시작한 공격은 끝까지 한다(고정 전에도 취소하지 않는다). 표적이 유효하면 그 방향으로,
	// 기절·사망·탈출·구역 이탈로 사라졌으면 지금 몸이 보는 방향으로 고정한다.
	FVector Direction = IsEligibleTarget(Target)
		? (Target->GetActorLocation() - Octo->GetActorLocation()).GetSafeNormal2D()
		: Octo->GetActorForwardVector().GetSafeNormal2D();
	if (State.Type == EPDOctoAttackType::Leap)
	{
		// 도약: 표적 발밑을 한 번 더 검사하고(유효할 때만 바뀐다) 마지막으로 유효했던 착지점을 굳힌다. 방향은 착지점 쪽이다.
		UpdateLeapGoal(true);
		const FVector ToGoal = (LeapGoal - Octo->GetActorLocation()).GetSafeNormal2D();
		if (!ToGoal.IsNearlyZero()) Direction = ToGoal;
	}
	if (!Direction.IsNearlyZero()) State.LockedDirection = Direction;
	// 단계는 그대로다. 이후에는 표적의 현재 위치로 방향을 바꾸지 않는다.
	State.bLocked = true;
}

void UPDOctoAttackComponent::AdvancePhase()
{
	if (!IsAttacking()) return;
	if (State.Phase == EPDOctoAttackPhase::Recovery)
	{
		Finish(EPDOctoAttackResult::Completed);
		return;
	}
	// 전조 끝까지 고정하지 않았으면(고정 시각 ≥ 전조) 지금 고정한다.
	if (State.Phase == EPDOctoAttackPhase::Windup && !State.bLocked) LockTarget();
	if (State.Type == EPDOctoAttackType::Charge)
	{
		// 돌진: 전조가 끝나면 제자리 회전 가속, 그것이 끝나면 굴러가기 시작한다. 끝은 이동 갱신이 정한다(EndCharge).
		if (State.Phase == EPDOctoAttackPhase::Windup)
		{
			if (GetConfig().ChargeSpinUpSeconds > 0.0f) BeginChargeSpinUp();
			else BeginChargeMove();
		}
		else if (State.Phase == EPDOctoAttackPhase::Execute && State.Step == 0 && !bCharging)
		{
			BeginChargeMove();
		}
		return;
	}
	if (State.Type == EPDOctoAttackType::Leap)
	{
		// 도약: 전조가 끝나면 도움닫기 뒤 날아가기 시작한다. 끝은 비행·낙하 갱신이 정한다(BeginLeapRecovery).
		if (State.Phase == EPDOctoAttackPhase::Windup) BeginLeapRunUp();
		return;
	}
	if (State.Type == EPDOctoAttackType::Throw)
	{
		// 투척: 내려찍기 → 돌 솟음 → 돌마다 집기·조준·던진 뒤 → 회복.
		AdvanceThrow();
		return;
	}
	if (State.Type == EPDOctoAttackType::Transform)
	{
		// 변신: 변신 시간이 끝나면 끝난다(무적 해제·2페이즈 전환은 페이즈 컴포넌트가 한다).
		Finish(EPDOctoAttackResult::Completed);
		return;
	}

	const int32 StrikeIndex = State.Phase == EPDOctoAttackPhase::Windup ? 0 : State.Step;
	StrikeHits.Reset();
	ApplyMeleeStrike(StrikeIndex);

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	const int32 NextStrike = StrikeIndex + 1;
	if (NextStrike < MeleeStrikeCount)
	{
		SetPhase(EPDOctoAttackPhase::Execute, static_cast<uint8>(NextStrike));
		Timers.SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase,
			FMath::Max(GetMeleeSegmentSeconds(NextStrike), PDOctoAttack::MinTimerSeconds), false);
		return;
	}
	SetPhase(EPDOctoAttackPhase::Recovery, 0);
	Timers.SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase,
		FMath::Max(GetConfig().MeleeRecoverySeconds, PDOctoAttack::MinTimerSeconds), false);
}

void UPDOctoAttackComponent::CancelAttack()
{
	if (!IsAttacking()) return;
	PendingComboTarget.Reset();
	if (State.Type == EPDOctoAttackType::Charge && State.Phase != EPDOctoAttackPhase::Recovery) LastChargeEnd = EPDOctoChargeEnd::None;
	if (State.Type == EPDOctoAttackType::Leap && State.Phase != EPDOctoAttackPhase::Recovery) LastLeapEnd = EPDOctoLeapEnd::None;
	// 투척 중 정리: 바닥·손·비행·꽂힌 돌을 모두 없앤다.
	if (State.Type == EPDOctoAttackType::Throw) ClearRocks();
	Finish(EPDOctoAttackResult::Cancelled);
}

void UPDOctoAttackComponent::Finish(const EPDOctoAttackResult Result)
{
	UWorld* World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(PhaseTimer);
		World->GetTimerManager().ClearTimer(LockTimer);
	}
	LastResult = Result;
	const UPDOctoConfigData& Config = GetConfig();
	const float Now = World ? World->GetTimeSeconds() : 0.0f;
	// 끝난 방식과 관계없이 그 공격의 재사용 대기를 둔다(같은 공격을 바로 다시 시작하지 않는다).
	if (State.Type == EPDOctoAttackType::Melee) NextMeleeTime = Now + Config.MeleeCooldownSeconds;
	if (State.Type == EPDOctoAttackType::Charge) NextChargeTime = Now + Config.ChargeCooldownSeconds;
	if (State.Type == EPDOctoAttackType::Leap) NextLeapTime = Now + Config.LeapCooldownSeconds;
	if (State.Type == EPDOctoAttackType::Throw) NextThrowTime = Now + Config.ThrowCooldownSeconds;
	// 패턴 선택(연속 금지·공격 사이 휴식)이 읽는다.
	if (State.Type != EPDOctoAttackType::None)
	{
		LastAttackType = State.Type;
		LastAttackEndTime = Now;
	}
	// 이번 투척의 돌 목록만 비운다. 날아가는 돌·꽂힌 돌은 그대로 두고(정리는 ClearRocks), 목록은 AllRocks에 남는다.
	ThrowRocks.Reset();
	bHasThrowGoal = false;
	// 도움닫기·날아가는 중·떨어지는 중 정리(사망·레이드 종료·상태 이탈): 이동 설정·중력을 되돌린다.
	if (bLeapRunningUp || bLeapFlying || bLeapFalling) StopLeapMovement();
	// 굴러가는 중·감속 중 정리(사망·레이드 종료·상태 이탈): 이동 설정을 되돌리고 멈춘다.
	if (bCharging) StopChargeMovement();
	// 플레이어 차단 해제는 겹친 플레이어가 빠진 뒤 복원한다. 사망하면 캡슐 충돌이 꺼지므로 바로 되돌린다.
	if (const APDOcto* Octo = GetOcto(); Octo && !Octo->IsAlive()) EndPawnOverlapGrace();
	else BeginPawnOverlapGraceCheck();
	AttackTarget.Reset();
	ThrowAimTarget = nullptr;
	StrikeHits.Reset();
	EndRotationControl();
	SetComponentTickEnabled(false);
	State.bLocked = false;
	State.bCombo = false;
	State.Type = EPDOctoAttackType::None;
	SetPhase(EPDOctoAttackPhase::None, 0);
}

void UPDOctoAttackComponent::SetPhase(const EPDOctoAttackPhase Phase, const uint8 Step)
{
	const FPDOctoAttackState Previous = State;
	State.Phase = Phase;
	State.Step = Step;
	State.PhaseStartServerTime = GetServerTime();
	PresentState(Previous);
}

// ---------------------------------------------------------------------------
// 시간

float UPDOctoAttackComponent::GetMeleeSegmentSeconds(const int32 Step) const
{
	const UPDOctoConfigData& Config = GetConfig();
	switch (Step)
	{
	case 0: return State.bCombo ? Config.MeleeComboWindupSeconds : Config.MeleeWindupSeconds;
	case 1: return Config.MeleeSecondStrikeSeconds;
	default: return Config.MeleeFinisherSeconds;
	}
}

float UPDOctoAttackComponent::GetMeleeStrikeTime(const int32 StrikeIndex) const
{
	float Seconds = 0.0f;
	for (int32 Step = 0; Step <= FMath::Min(StrikeIndex, MeleeStrikeCount - 1); ++Step) Seconds += GetMeleeSegmentSeconds(Step);
	return Seconds;
}

void UPDOctoAttackComponent::GetAnimTiming(const FPDOctoMeleeAnim& Anim, const float SegmentSeconds, float& OutStartSeconds, float& OutPlayRate)
{
	OutStartSeconds = 0.0f;
	OutPlayRate = 1.0f;
	if (Anim.StrikeSeconds <= 0.0f || SegmentSeconds <= 0.0f) return;
	if (SegmentSeconds < Anim.StrikeSeconds)
	{
		// 구간이 짧으면 앞부분(팔을 드는 동작)을 건너뛰어 원래 속도를 유지한다.
		OutStartSeconds = Anim.StrikeSeconds - SegmentSeconds;
	}
	else
	{
		// 구간이 길면 휘두르기 전 부분을 느리게 재생해 휘두르는 순간을 판정 시각에 맞춘다(전조를 늘린다).
		OutPlayRate = Anim.StrikeSeconds / SegmentSeconds;
	}
}

// ---------------------------------------------------------------------------
// 판정 (서버)

FVector UPDOctoAttackComponent::GetStrikeDirection() const
{
	const FVector Locked = FVector(State.LockedDirection).GetSafeNormal2D();
	const APDOcto* Octo = GetOcto();
	return !Locked.IsNearlyZero() || !Octo ? Locked : Octo->GetActorForwardVector().GetSafeNormal2D();
}

FVector UPDOctoAttackComponent::GetFinisherCenter() const
{
	const APDOcto* Octo = GetOcto();
	const UWorld* World = GetWorld();
	if (!Octo || !World) return FVector::ZeroVector;
	// 옥토 캡슐 중심 높이에서 고정 방향으로 (캡슐 반경 + 중심 거리). 사이에 벽이 있으면 벽 앞까지 당긴다(벽 너머 판정·FX 방지).
	const FVector Origin = Octo->GetActorLocation();
	const float Distance = Octo->GetCapsuleComponent()->GetScaledCapsuleRadius() + GetConfig().MeleeFinisherStrike.CenterDistance;
	const FVector Center = Origin + GetStrikeDirection() * Distance;
	FHitResult Wall;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDOctoFinisherCenter), false, Octo);
	return World->LineTraceSingleByChannel(Wall, Origin, Center, ECC_Visibility, Params) ? Wall.Location : Center;
}

int32 UPDOctoAttackComponent::ApplyMeleeStrike(const int32 StrikeIndex)
{
	APDOcto* Octo = GetOcto();
	UPDAbilitySystemComponent* SourceASC = Octo ? Octo->GetPDAbilitySystemComponent() : nullptr;
	if (!SourceASC || !Octo->HasAuthority()) return 0;
	const UPDOctoConfigData& Config = GetConfig();
	// 1·2타는 옥토 기준 부채꼴, 마무리는 옥토 앞 원. 넉백은 각 타격 중심에서 대상 쪽으로 민다.
	const bool bFinisher = StrikeIndex >= MeleeStrikeCount - 1;
	const FPDOctoStrikeEffect& Effect = bFinisher ? Config.MeleeFinisherStrike.Effect : Config.MeleeNormalStrike.Effect;
	const FVector StrikeOrigin = bFinisher ? GetFinisherCenter() : Octo->GetActorLocation();
	if (IsStrikeDebugEnabled())
	{
		// 그리는 범위는 옥토 발 높이. 일반 타격 거리는 캡슐 표면부터 잰다(대상 반경은 그리지 않는다).
		const float FootZ = Octo->GetActorLocation().Z - Octo->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Direction(GetStrikeDirection());
		if (bFinisher) DrawStrikeArea(FVector(StrikeOrigin.X, StrikeOrigin.Y, FootZ), Direction, Config.MeleeFinisherStrike.Radius, 360.0f);
		else DrawStrikeArea(FVector(StrikeOrigin.X, StrikeOrigin.Y, FootZ), Direction,
			Octo->GetCapsuleComponent()->GetScaledCapsuleRadius() + Config.MeleeNormalStrike.Reach, Config.MeleeNormalStrike.AngleDegrees);
	}
	int32 Hits = 0;
	// 플레이어 몸만 맞는다(최대 4명, 액터 전체 순회 없음). 기절자도 범위 안이면 피해를 받고, 넉백은 공용 넉백이 거부한다(D06).
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PlayerController = It->Get();
		APDCharacterBase* Candidate = PlayerController ? Cast<APDCharacterBase>(PlayerController->GetPawn()) : nullptr;
		if (!Candidate || Candidate == Octo || Candidate->IsDead()) continue;
		const TObjectKey<AActor> Key(Candidate);
		if (StrikeHits.Contains(Key)) continue;
		if (bFinisher ? !IsInFinisherArea(*Candidate, StrikeOrigin) : !IsInNormalStrikeArea(*Candidate)) continue;
		// 이번 타격의 기록. 같은 타격이 같은 대상에게 다시 적용되지 않는다.
		StrikeHits.Add(Key);
		if (ApplyStrikeEffect(*Candidate, Effect, StrikeOrigin)) ++Hits;
	}
	return Hits;
}

bool UPDOctoAttackComponent::ApplyStrikeEffect(APDCharacterBase& Candidate, const FPDOctoStrikeEffect& Effect, const FVector& Origin)
{
	APDOcto* Octo = GetOcto();
	UPDAbilitySystemComponent* SourceASC = Octo ? Octo->GetPDAbilitySystemComponent() : nullptr;
	UPDAbilitySystemComponent* TargetASC = Candidate.GetPDAbilitySystemComponent();
	// Instigator는 옥토 ASC의 소유자(옥토), EffectCauser는 옥토다. 플레이어 사망 기록의 처치자가 옥토로 남는다.
	if (!SourceASC || !TargetASC || !UPDGE_Damage::ApplyDamage(*SourceASC, *TargetASC, Effect.Damage, Octo, Effect.Penetration)) return false;
	if (!Effect.HasKnockback()) return true;
	if (UPDKnockbackComponent* Knockback = Candidate.FindComponentByClass<UPDKnockbackComponent>())
	{
		FPDKnockbackRequest Request;
		Request.Direction = (Candidate.GetActorLocation() - Origin).GetSafeNormal2D();
		if (Request.Direction.IsNearlyZero()) Request.Direction = GetStrikeDirection();
		Request.HorizontalSpeed = Effect.KnockbackHorizontalSpeed;
		Request.VerticalSpeed = Effect.KnockbackVerticalSpeed;
		// 피해로 기절·사망했으면 공용 진입 조건이 거부한다.
		Knockback->ApplyKnockback(Request);
	}
	return true;
}

AActor* UPDOctoAttackComponent::FindComboTarget() const
{
	const APDOcto* Octo = GetOcto();
	if (!Octo) return nullptr;
	const UPDOctoConfigData& Config = GetConfig();
	const FVector Forward = Octo->GetActorForwardVector().GetSafeNormal2D();
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(Config.MeleeComboAngleDegrees * 0.5f));
	AActor* Best = nullptr;
	float BestDistance = TNumericLimits<float>::Max();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PlayerController = It->Get();
		APawn* Candidate = PlayerController ? PlayerController->GetPawn() : nullptr;
		if (!IsEligibleTarget(Candidate)) continue;
		const float Distance = Octo->GetSurfaceDistance2D(*Candidate);
		if (Distance > Config.MeleeStartRange || Distance >= BestDistance
			|| !OverlapsVertically(*Candidate, Config.MeleeHeightTolerance)) continue;
		const FVector ToCandidate = (Candidate->GetActorLocation() - Octo->GetActorLocation()).GetSafeNormal2D();
		if (!ToCandidate.IsNearlyZero() && FVector::DotProduct(Forward, ToCandidate) < MinDot) continue;
		Best = Candidate;
		BestDistance = Distance;
	}
	return Best;
}

bool UPDOctoAttackComponent::IsInNormalStrikeArea(const AActor& Candidate) const
{
	const APDOcto* Octo = GetOcto();
	const FPDOctoMeleeStrike& Strike = GetConfig().MeleeNormalStrike;
	if (!Octo || Octo->GetSurfaceDistance2D(Candidate) > Strike.Reach
		|| !OverlapsVertically(Candidate, GetConfig().MeleeHeightTolerance))
	{
		return false;
	}
	if (Strike.AngleDegrees < 360.0f)
	{
		// 고정 방향을 쓴다. 몸이 다 돌지 못했어도 판정 범위는 바뀌지 않는다.
		const FVector ToCandidate = (Candidate.GetActorLocation() - Octo->GetActorLocation()).GetSafeNormal2D();
		const float MinDot = FMath::Cos(FMath::DegreesToRadians(Strike.AngleDegrees * 0.5f));
		if (!ToCandidate.IsNearlyZero() && FVector::DotProduct(GetStrikeDirection(), ToCandidate) < MinDot) return false;
	}
	return HasClearLine(Octo->GetActorLocation(), Candidate);
}

bool UPDOctoAttackComponent::IsInFinisherArea(const AActor& Candidate, const FVector& Center) const
{
	// 대상 캡슐이 원에 닿으면 맞는다(수평). 세로 겹침은 옥토 기준, 가림은 원 중심에서 본다.
	float CandidateRadius = 0.0f;
	float CandidateHalfHeight = 0.0f;
	Candidate.GetSimpleCollisionCylinder(CandidateRadius, CandidateHalfHeight);
	const UPDOctoConfigData& Config = GetConfig();
	return FVector::Dist2D(Center, Candidate.GetActorLocation()) <= Config.MeleeFinisherStrike.Radius + CandidateRadius
		&& OverlapsVertically(Candidate, Config.MeleeHeightTolerance)
		&& HasClearLine(Center, Candidate);
}

namespace PDOctoStrikeDebug
{
	static TAutoConsoleVariable<int32> CVarDebugStrikes(
		TEXT("PADO.Octo.DebugStrikes"), 0,
		TEXT("1: draw Octo strike areas (melee sector, finisher circle, charge sweep, leap landing, rock impact) on the server world for 2 seconds."),
		ECVF_Cheat);
	constexpr float DrawSeconds = 2.0f;
	constexpr int32 ArcSegments = 24;
	/** 바닥과 겹쳐 묻히지 않게 조금 띄운다. */
	constexpr float FloorLift = 5.0f;
}

bool UPDOctoAttackComponent::IsStrikeDebugEnabled()
{
#if ENABLE_DRAW_DEBUG
	return PDOctoStrikeDebug::CVarDebugStrikes.GetValueOnGameThread() > 0;
#else
	return false;
#endif
}

void UPDOctoAttackComponent::DrawStrikeArea(const FVector& Center, const FVector& Direction, const float Radius, const float AngleDegrees) const
{
#if ENABLE_DRAW_DEBUG
	const UWorld* World = GetWorld();
	if (!World || Radius <= 0.0f) return;
	const FVector Origin = Center + FVector(0.0f, 0.0f, PDOctoStrikeDebug::FloorLift);
	const FVector Forward = Direction.GetSafeNormal2D().IsNearlyZero() ? FVector::ForwardVector : Direction.GetSafeNormal2D();
	const float Angle = FMath::Clamp(AngleDegrees, 0.0f, 360.0f);
	const bool bCircle = Angle >= 360.0f;
	const float StartYaw = bCircle ? 0.0f : -Angle * 0.5f;
	FVector Previous = Origin + Forward.RotateAngleAxis(StartYaw, FVector::UpVector) * Radius;
	if (!bCircle) DrawDebugLine(World, Origin, Previous, FColor::Red, false, PDOctoStrikeDebug::DrawSeconds, 0, 3.0f);
	for (int32 Index = 1; Index <= PDOctoStrikeDebug::ArcSegments; ++Index)
	{
		const float Yaw = StartYaw + Angle * Index / PDOctoStrikeDebug::ArcSegments;
		const FVector Next = Origin + Forward.RotateAngleAxis(Yaw, FVector::UpVector) * Radius;
		DrawDebugLine(World, Previous, Next, FColor::Red, false, PDOctoStrikeDebug::DrawSeconds, 0, 3.0f);
		Previous = Next;
	}
	if (!bCircle) DrawDebugLine(World, Origin, Previous, FColor::Red, false, PDOctoStrikeDebug::DrawSeconds, 0, 3.0f);
#endif
}

bool UPDOctoAttackComponent::IsEligibleTarget(const AActor* Target) const
{
	const APDOcto* Octo = GetOcto();
	const APDOctoAIController* Controller = Octo ? Cast<APDOctoAIController>(Octo->GetController()) : nullptr;
	return Controller && Controller->IsEligibleTarget(Target);
}

bool UPDOctoAttackComponent::OverlapsVertically(const AActor& Other, const float Tolerance) const
{
	const APDOcto* Octo = GetOcto();
	if (!Octo) return false;
	// 두 캡슐의 세로 범위가 겹쳐야 한다(+여유). 몸이 커지면 범위도 함께 커진다.
	float OtherRadius = 0.0f;
	float OtherHalfHeight = 0.0f;
	Other.GetSimpleCollisionCylinder(OtherRadius, OtherHalfHeight);
	const float OwnHalfHeight = Octo->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return FMath::Abs(Other.GetActorLocation().Z - Octo->GetActorLocation().Z) <= OwnHalfHeight + OtherHalfHeight + Tolerance;
}

bool UPDOctoAttackComponent::HasClearLine(const FVector& Start, const AActor& Other, const AActor* ExtraIgnore) const
{
	const AActor* Owner = GetOwner();
	if (!Owner) return false;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDOctoMelee), false, Owner);
	Params.AddIgnoredActor(&Other);
	if (ExtraIgnore) Params.AddIgnoredActor(ExtraIgnore);
	return !GetWorld()->LineTraceTestByChannel(Start, Other.GetActorLocation(), ECC_Visibility, Params);
}

// ---------------------------------------------------------------------------
// 몸 회전 (서버)

void UPDOctoAttackComponent::TickComponent(const float DeltaTime, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->HasAuthority() || !IsAttacking())
	{
		SetComponentTickEnabled(false);
		return;
	}
	if (State.Phase == EPDOctoAttackPhase::Windup && !State.bLocked)
	{
		// 고정 전에는 표적 쪽으로 돈다. 표적이 기절·사망·탈출·구역 이탈로 사라졌으면 그 자리에서 멈추고 공격은 계속한다.
		const AActor* Target = AttackTarget.Get();
		if (IsEligibleTarget(Target)) TurnToward((Target->GetActorLocation() - Octo->GetActorLocation()).GetSafeNormal2D(), DeltaTime);
		if (State.Type == EPDOctoAttackType::Leap) UpdateLeapGoal(false);
		return;
	}
	if (State.Type == EPDOctoAttackType::Throw && State.Phase == EPDOctoAttackPhase::Execute)
	{
		// 투척: 집을 돌·조준 표적·고정 방향 쪽으로 돈다.
		TickThrow(DeltaTime);
		return;
	}
	if (State.Phase == EPDOctoAttackPhase::Windup || State.Phase == EPDOctoAttackPhase::Execute)
	{
		TurnToward(State.LockedDirection, DeltaTime);
	}
	if (bCharging) UpdateCharge(DeltaTime);
	if (bLeapRunningUp) UpdateLeapRunUp(DeltaTime);
	else if (bLeapFlying) UpdateLeapFlight(DeltaTime);
	else if (bLeapFalling) UpdateLeapFall(DeltaTime);
}

float UPDOctoAttackComponent::GetTurnRateDegrees() const
{
	const UPDOctoConfigData& Config = GetConfig();
	switch (State.Type)
	{
	case EPDOctoAttackType::Charge: return Config.ChargeTurnRateDegrees;
	case EPDOctoAttackType::Leap: return Config.LeapTurnRateDegrees;
	case EPDOctoAttackType::Throw: return Config.ThrowTurnRateDegrees;
	default: return Config.MeleeTurnRateDegrees;
	}
}

void UPDOctoAttackComponent::TurnToward(const FVector& Direction, const float DeltaTime)
{
	APDOcto* Octo = GetOcto();
	const float TurnStep = GetTurnRateDegrees() * DeltaTime;
	if (!Octo || Direction.IsNearlyZero() || TurnStep <= 0.0f) return;
	const float CurrentYaw = Octo->GetActorRotation().Yaw;
	const float NewYaw = FMath::FixedTurn(CurrentYaw, Direction.Rotation().Yaw, TurnStep);
	if (!FMath::IsNearlyEqual(NewYaw, CurrentYaw)) Octo->SetActorRotation(FRotator(0.0f, NewYaw, 0.0f));
}

void UPDOctoAttackComponent::BeginRotationControl()
{
	APDOcto* Octo = GetOcto();
	if (!Octo || bRotationControlled) return;
	// 주시(Focus)는 그대로 두고 몸 회전만 공격이 맡는다. 끝나면 BP 설정으로 되돌린다.
	bSavedUseControllerRotationYaw = Octo->bUseControllerRotationYaw;
	Octo->bUseControllerRotationYaw = false;
	if (UCharacterMovementComponent* Movement = Octo->GetCharacterMovement())
	{
		bSavedOrientRotationToMovement = Movement->bOrientRotationToMovement;
		bSavedUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = false;
	}
	bRotationControlled = true;
}

void UPDOctoAttackComponent::EndRotationControl()
{
	APDOcto* Octo = GetOcto();
	if (!Octo || !bRotationControlled) return;
	Octo->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
	if (UCharacterMovementComponent* Movement = Octo->GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = bSavedOrientRotationToMovement;
		Movement->bUseControllerDesiredRotation = bSavedUseControllerDesiredRotation;
	}
	bRotationControlled = false;
}

// ---------------------------------------------------------------------------
// 동작 연출 (모든 기기, 판정과 무관)

void UPDOctoAttackComponent::OnRep_State(const FPDOctoAttackState& PreviousState)
{
	PresentState(PreviousState);
}

void UPDOctoAttackComponent::PresentState(const FPDOctoAttackState& PreviousState)
{
	if (GetNetMode() == NM_DedicatedServer) return;
	// 고정 방향만 바뀐 복제(같은 공격·같은 단계)는 동작을 다시 시작하지 않는다.
	const bool bChanged = State.AttackId != PreviousState.AttackId || State.Phase != PreviousState.Phase || State.Step != PreviousState.Step;
	if (!bChanged) return;

	// 단계가 바뀌면 이전 단계에서 예약한 늦은 동작 시작은 버린다.
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(AnimStartTimer);
	// 돌진 전조 몸 FX는 돌진 전조 동안만 켠다(다음 단계·취소·다른 공격이면 끈다).
	if (State.Type != EPDOctoAttackType::Charge || State.Phase != EPDOctoAttackPhase::Windup) StopChargeWindupFX();
	const APDOcto* Octo = GetOcto();
	USkeletalMeshComponent* Mesh = Octo ? Octo->GetMesh() : nullptr;
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (State.Phase == EPDOctoAttackPhase::None)
	{
		StopAttackAnim(PDOctoAttack::AnimBlendOutSeconds);
		return;
	}
	if (State.Type == EPDOctoAttackType::Charge)
	{
		if (AnimInstance) PresentCharge(FMath::Max(0.0f, GetServerTime() - State.PhaseStartServerTime));
		return;
	}
	if (State.Type == EPDOctoAttackType::Throw)
	{
		// 내려찍기 FX는 동작이 없어도 띄운다.
		PresentThrow(FMath::Max(0.0f, GetServerTime() - State.PhaseStartServerTime));
		return;
	}
	if (State.Type == EPDOctoAttackType::Leap)
	{
		// 착지 FX는 동작이 없어도 띄운다.
		PresentLeap(FMath::Max(0.0f, GetServerTime() - State.PhaseStartServerTime));
		return;
	}
	if (State.Type == EPDOctoAttackType::Transform)
	{
		// 변신 시작 FX는 동작이 없어도 띄운다.
		PresentTransform(FMath::Max(0.0f, GetServerTime() - State.PhaseStartServerTime));
		return;
	}
	switch (State.Phase)
	{
	case EPDOctoAttackPhase::Recovery:
		// 마무리 동작의 남은 부분은 원래 속도로 재생한다.
		if (UAnimMontage* Montage = ActiveMontage.Get(); Montage && AnimInstance) AnimInstance->Montage_SetPlayRate(Montage, 1.0f);
		return;
	default:
		break;
	}

	// 늦게 받은 참가자는 서버 단계 시작 이후 흐른 만큼 앞에서 시작한다.
	const float Elapsed = FMath::Max(0.0f, GetServerTime() - State.PhaseStartServerTime);
	const float SegmentSeconds = GetMeleeSegmentSeconds(State.Step);
	// 이 구간 끝(서버 판정 시각)에 타격 FX를 띄운다. 이미 지났으면(늦게 받음) 띄우지 않는다.
	const float StrikeDelay = SegmentSeconds - Elapsed;
	if (State.Step < MeleeStrikeCount && StrikeDelay > 0.0f)
	{
		GetWorld()->GetTimerManager().SetTimer(StrikeFXTimers[State.Step], FTimerDelegate::CreateUObject(this,
			&ThisClass::SpawnStrikeFX, State.AttackId, State.Step), StrikeDelay, false);
	}

	if (!AnimInstance) return;
	const FPDOctoMeleeAnim* Anim = GetMeleeAnimForStep(State.Step);
	if (State.Phase == EPDOctoAttackPhase::Windup)
	{
		// 전조: 휘두르는 순간이 전조 끝에 오도록 앞부분을 늦춰(또는 건너뛰어) 처음부터 재생한다.
		if (!Anim || !Anim->IsValidAnim()) return;
		float StartSeconds = 0.0f;
		float PlayRate = 1.0f;
		GetAnimTiming(*Anim, SegmentSeconds, StartSeconds, PlayRate);
		PlayStepAnim(State.AttackId, State.Step, StartSeconds + Elapsed * PlayRate, PlayRate, PDOctoAttack::AnimBlendInSeconds);
		return;
	}

	// 실행(다음 타격까지의 간격): 방금 휘두른 동작은 끊지 않고 원래 속도로 팔로스루를 이어 간다.
	if (UAnimMontage* Previous = ActiveMontage.Get()) AnimInstance->Montage_SetPlayRate(Previous, 1.0f);
	if (!Anim || !Anim->IsValidAnim()) return;
	// 다음 동작은 원래 속도로, 휘두르는 순간이 다음 판정 시각에 오도록 늦게 시작해 이전 동작에서 섞여 들어온다.
	float Delay = 0.0f;
	float StartSeconds = 0.0f;
	GetChainedAnimTiming(*Anim, SegmentSeconds, Elapsed, Delay, StartSeconds);
	if (Delay > 0.0f)
	{
		GetWorld()->GetTimerManager().SetTimer(AnimStartTimer, FTimerDelegate::CreateUObject(this, &ThisClass::PlayStepAnim,
			State.AttackId, State.Step, StartSeconds, 1.0f, PDOctoAttack::ChainBlendInSeconds), Delay, false);
		return;
	}
	PlayStepAnim(State.AttackId, State.Step, StartSeconds, 1.0f, PDOctoAttack::ChainBlendInSeconds);
}

void UPDOctoAttackComponent::SpawnStrikeFX(const uint8 AttackId, const uint8 Step)
{
	// 같은 공격이 아직 진행 중일 때만 띄운다(사망·레이드 종료 정리는 예약을 지운다).
	// 서버 단계 진행이 같은 순간 먼저 일어날 수 있으므로 단계는 비교하지 않는다.
	const APDOcto* Octo = GetOcto();
	UWorld* World = GetWorld();
	if (!Octo || !World || !IsAttacking() || State.AttackId != AttackId) return;
	const UPDOctoConfigData& Config = GetConfig();
	const FVector Direction = GetStrikeDirection();
	const FRotator Facing(0.0f, Direction.Rotation().Yaw, 0.0f);
	const float CapsuleRadius = Octo->GetCapsuleComponent()->GetScaledCapsuleRadius();

	if (Step < MeleeStrikeCount - 1)
	{
		// 일반 타격: 휘두른 손 위치. 손 본이 없으면 옥토 앞쪽 캡슐 표면.
		PlayOctoSounds(Config.MeleeSwingSounds, Octo->GetActorLocation() + Direction * CapsuleRadius);
		if (!Config.MeleeStrikeFX) return;
		const FPDOctoMeleeAnim* Anim = GetMeleeAnimForStep(Step);
		const USkeletalMeshComponent* Mesh = Octo->GetMesh();
		const FName Bone = Anim ? Anim->StrikeBone : NAME_None;
		const FVector Location = Mesh && !Bone.IsNone() && Mesh->DoesSocketExist(Bone)
			? Mesh->GetSocketLocation(Bone)
			: Octo->GetActorLocation() + Direction * CapsuleRadius;
		SpawnFX(Config.MeleeStrikeFX, Location, Facing, Config.MeleeStrikeFXScale);
		return;
	}

	// 마무리: 판정과 같은 원. 중심 바닥에 균열, 테두리 바닥에 흙먼지(바깥쪽을 봄).
	auto ToGround = [this](const FVector& Point) { return FindFXGround(Point); };
	const FVector Center = GetFinisherCenter();
	PDOctoFX::PlayCameraShake(this, Config.MeleeFinisherShake, Center);
	PlayOctoSounds(Config.MeleeFinisherSounds, Center);
	if (Config.MeleeFinisherCenterFX)
	{
		SpawnFX(Config.MeleeFinisherCenterFX, ToGround(Center), Facing, Config.MeleeFinisherCenterFXScale);
	}
	if (!Config.MeleeFinisherEdgeFX) return;
	const int32 Count = FMath::Clamp(Config.MeleeFinisherEdgeFXCount, 1, 16);
	const float EdgeRadius = Config.MeleeFinisherStrike.Radius + Config.MeleeFinisherEdgeFXOffset;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// 고정 방향(정면)부터 같은 간격으로 돈다.
		const float Yaw = Facing.Yaw + 360.0f * Index / Count;
		const FVector Outward = FRotator(0.0f, Yaw, 0.0f).Vector();
		SpawnFX(Config.MeleeFinisherEdgeFX, ToGround(Center + Outward * EdgeRadius),
			FRotator(0.0f, Yaw, 0.0f), Config.MeleeFinisherEdgeFXScale);
	}
}

FVector UPDOctoAttackComponent::FindFXGround(FVector Point) const
{
	// 옥토 캡슐 높이 범위에서 아래로 한 번 트레이스하고, 바닥이 없으면 옥토 발밑 높이를 쓴다(FX 위치 전용).
	const APDOcto* Octo = GetOcto();
	const UWorld* World = GetWorld();
	if (!Octo || !World) return Point;
	const float HalfHeight = Octo->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDOctoFXGround), false, Octo);
	FHitResult Ground;
	if (World->LineTraceSingleByChannel(Ground, Point + FVector(0.0f, 0.0f, HalfHeight),
		Point - FVector(0.0f, 0.0f, HalfHeight * 2.0f), ECC_Visibility, Params))
	{
		return FVector(Ground.ImpactPoint);
	}
	Point.Z -= HalfHeight;
	return Point;
}

void UPDOctoAttackComponent::SpawnFX(UFXSystemAsset* System, const FVector& Location, const FRotator& Rotation, const float Scale) const
{
	PDOctoFX::SpawnAtLocation(this, System, Location, Rotation, Scale);
}

void UPDOctoAttackComponent::PlayOctoSounds(const TArray<FPDOctoSound>& Sounds, const FVector& Location, USceneComponent* AttachTo) const
{
	const UPDOctoConfigData& Config = GetConfig();
	PDOctoFX::PlaySounds(this, Sounds, Location, Config.SoundAttenuation, Config.SoundClass, AttachTo);
}

void UPDOctoAttackComponent::GetChainedAnimTiming(const FPDOctoMeleeAnim& Anim, const float SegmentSeconds, const float ElapsedSeconds,
	float& OutDelay, float& OutStartSeconds)
{
	// 구간 시작 후 (구간 - 휘두르는 순간)이 지났을 때 동작의 처음이 온다. 구간이 더 짧으면 앞부분을 건너뛴다.
	// 휘두르는 순간을 정하지 않은 동작은 구간 시작부터 원래 속도로 재생한다.
	const float Position = Anim.StrikeSeconds > 0.0f ? ElapsedSeconds - (SegmentSeconds - Anim.StrikeSeconds) : ElapsedSeconds;
	OutDelay = FMath::Max(0.0f, -Position);
	OutStartSeconds = FMath::Max(0.0f, Position);
}

void UPDOctoAttackComponent::PlayStepAnim(const uint8 AttackId, const uint8 Step, const float StartSeconds, const float PlayRate,
	const float BlendInSeconds)
{
	// 늦게 시작하는 동안 공격이 끝나거나 다음 단계로 넘어갔으면 재생하지 않는다.
	if (State.AttackId != AttackId || State.Step != Step
		|| (State.Phase != EPDOctoAttackPhase::Windup && State.Phase != EPDOctoAttackPhase::Execute))
	{
		return;
	}
	const FPDOctoMeleeAnim* Anim = GetMeleeAnimForStep(Step);
	const APDOcto* Octo = GetOcto();
	UAnimInstance* AnimInstance = Octo && Octo->GetMesh() ? Octo->GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimInstance || !Anim || !Anim->IsValidAnim() || PlayRate <= 0.0f || StartSeconds >= Anim->GetLength())
	{
		return;
	}
	// 같은 슬롯의 이전 동작은 새 동작의 블렌드 인 동안 섞이며 빠진다.
	// 섹션 끝에서 다음 섹션으로 흘러가지 않게 끊는다(끝나기 전 몽타주의 자동 블렌드 아웃으로 기본 자세로 돌아간다).
	// 앞 구간 동작이 더 길게 섞여 나가도록 정했으면 그 시간으로 섞는다.
	FMontageBlendSettings BlendSettings;
	BlendSettings.Blend.BlendTime = ActiveMontage.IsValid() ? FMath::Max(BlendInSeconds, ActiveClipBlendOutSeconds) : BlendInSeconds;
	AnimInstance->Montage_PlayWithBlendSettings(Anim->Montage, BlendSettings, PlayRate, EMontagePlayReturnType::MontageLength,
		Anim->GetStartSeconds() + StartSeconds, true);
	AnimInstance->Montage_SetNextSection(Anim->Section, NAME_None, Anim->Montage);
	ActiveMontage = Anim->Montage;
	ActiveClipBlendOutSeconds = -1.0f;
}

bool FPDOctoMeleeAnim::IsValidAnim() const
{
	return IsValid(Montage) && !Section.IsNone() && Montage->GetSectionIndex(Section) != INDEX_NONE;
}

float FPDOctoMeleeAnim::GetStartSeconds() const
{
	if (!IsValidAnim()) return 0.0f;
	float Start = 0.0f;
	float End = 0.0f;
	Montage->GetSectionStartAndEndTime(Montage->GetSectionIndex(Section), Start, End);
	return Start;
}

float FPDOctoMeleeAnim::GetLength() const
{
	return IsValidAnim() ? Montage->GetSectionLength(Montage->GetSectionIndex(Section)) : 0.0f;
}

const FPDOctoMeleeAnim* UPDOctoAttackComponent::GetMeleeAnimForStep(const int32 Step) const
{
	const UPDOctoConfigData& Config = GetConfig();
	if (Step >= MeleeStrikeCount - 1) return &Config.MeleeFinisherAnim;
	const int32 Index = Step == 0 ? State.FirstAnim : State.SecondAnim;
	return Config.MeleeNormalAnims.IsValidIndex(Index) ? &Config.MeleeNormalAnims[Index] : nullptr;
}

void UPDOctoAttackComponent::StopAttackAnim(const float BlendOutSeconds)
{
	ClearPresentationTimers();
	UAnimMontage* Montage = ActiveMontage.Get();
	ActiveMontage.Reset();
	// 마지막 구간이 더 길게 섞여 나가도록 정했으면 그 시간으로 기본 자세에 섞는다.
	const float BlendOut = FMath::Max(BlendOutSeconds, ActiveClipBlendOutSeconds);
	ActiveClipBlendOutSeconds = -1.0f;
	const APDOcto* Octo = GetOcto();
	UAnimInstance* AnimInstance = Octo && Octo->GetMesh() ? Octo->GetMesh()->GetAnimInstance() : nullptr;
	if (Montage && AnimInstance && AnimInstance->Montage_IsActive(Montage)) AnimInstance->Montage_Stop(BlendOut, Montage);
}

int32 UPDOctoAttackComponent::PickNormalAnim(const int32 Exclude) const
{
	const int32 Count = GetConfig().MeleeNormalAnims.Num();
	if (Count <= 0) return INDEX_NONE;
	if (Count == 1) return 0;
	if (Exclude < 0 || Exclude >= Count) return FMath::RandRange(0, Count - 1);
	const int32 Pick = FMath::RandRange(0, Count - 2);
	return Pick >= Exclude ? Pick + 1 : Pick;
}

// ---------------------------------------------------------------------------

void UPDOctoAttackComponent::BeginPlay()
{
	Super::BeginPlay();
	// 돌진 중 바꾼 뒤 되돌릴 원래 Pawn 응답(BP 설정). 모든 기기가 같은 값으로 복원한다.
	if (const APDOcto* Octo = GetOcto()) DefaultPawnResponse = Octo->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn);
}

void UPDOctoAttackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PhaseTimer);
		World->GetTimerManager().ClearTimer(LockTimer);
		World->GetTimerManager().ClearTimer(OverlapGraceTimer);
		World->GetTimerManager().ClearTimer(ZombieDropTimer);
	}
	ClearPresentationTimers();
	// 옥토가 사라지면 남은 돌도 없앤다(서버).
	if (GetOwner() && GetOwner()->HasAuthority()) ClearRocks();
	Super::EndPlay(EndPlayReason);
}

void UPDOctoAttackComponent::ClearPresentationTimers()
{
	UWorld* World = GetWorld();
	if (!World) return;
	World->GetTimerManager().ClearTimer(AnimStartTimer);
	for (FTimerHandle& Timer : StrikeFXTimers) World->GetTimerManager().ClearTimer(Timer);
}

void UPDOctoAttackComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, State);
	DOREPLIFETIME(ThisClass, bPawnOverlapGrace);
	DOREPLIFETIME(ThisClass, ThrowAimTarget);
}
