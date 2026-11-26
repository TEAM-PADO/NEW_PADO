// UPDOctoAttackComponent 구현 중 2페이즈 변신:
// 공격 틀의 한 단계(Windup, 변신 시간)로 진행해 단계 복제·늦은 참가자 동작 맞춤·정리 경로(사망·레이드 종료·상태 이탈)를 함께 쓴다.
// 표적·판정·재사용 대기는 없다. 무적·성장·2페이즈 전환은 페이즈 컴포넌트(UPDOctoPhaseComponent)가 맡는다.
#include "PDOctoAttackComponent.h"

#include "PDOcto.h"
#include "PDOctoConfigData.h"
#include "PDOctoFX.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

namespace PDOctoTransformRules
{
	/** 단계 시작 뒤 이 시간이 지나 받은 참가자에게는 시작 FX를 띄우지 않는다. */
	constexpr float LateFXSeconds = 0.3f;
	constexpr float MinTimerSeconds = 0.001f;
}

bool UPDOctoAttackComponent::StartTransform()
{
	APDOcto* Octo = GetOcto();
	UWorld* World = GetWorld();
	if (!Octo || !World || !Octo->HasAuthority() || IsAttacking() || !Octo->IsAlive()) return false;
	const UPDOctoConfigData& Config = GetConfig();
	AttackTarget.Reset();
	PendingComboTarget.Reset();
	LastResult = EPDOctoAttackResult::None;
	StrikeHits.Reset();
	State.Type = EPDOctoAttackType::Transform;
	// 표적이 없다: 지금 보는 방향 그대로 고정(돌지 않는다).
	State.LockedDirection = Octo->GetActorForwardVector().GetSafeNormal2D();
	State.bLocked = true;
	State.bCombo = false;
	State.ChargeEnd = EPDOctoChargeEnd::None;
	State.LeapEnd = EPDOctoLeapEnd::None;
	++State.AttackId;
	if (UCharacterMovementComponent* Movement = Octo->GetCharacterMovement()) Movement->StopMovementImmediately();
	BeginRotationControl();
	SetComponentTickEnabled(true);
	SetPhase(EPDOctoAttackPhase::Windup, 0);
	World->GetTimerManager().SetTimer(PhaseTimer, this, &ThisClass::AdvancePhase,
		FMath::Max(Config.TransformSeconds, PDOctoTransformRules::MinTimerSeconds), false);
	return true;
}

void UPDOctoAttackComponent::SetTransformOverlapGrace(const bool bEnable)
{
	if (bEnable)
	{
		SetPawnOverlapGrace(true);
		return;
	}
	// 겹친 플레이어가 빠진 뒤 원래 Pawn 차단으로 되돌린다(돌진·도약과 같은 경로).
	BeginPawnOverlapGraceCheck();
}

bool UPDOctoAttackComponent::IsCapsuleBlocked(const FVector& Center, const float Radius, const float HalfHeight) const
{
	if (!GetOcto() || !GetWorld()) return true;
	ECollisionChannel Channel;
	FCollisionQueryParams Params;
	FCollisionResponseParams Responses;
	GetObstacleQuery(Channel, Params, Responses);
	return GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, Channel,
		FCollisionShape::MakeCapsule(Radius, HalfHeight), Params, Responses);
}

void UPDOctoAttackComponent::PresentTransform(const float ElapsedSeconds)
{
	if (State.Phase != EPDOctoAttackPhase::Windup) return;
	const UPDOctoConfigData& Config = GetConfig();
	// 변신 시작 순간 옥토 발밑. 늦게 받은 참가자에게는 다시 띄우지 않는다.
	if (const APDOcto* Octo = GetOcto(); Octo && ElapsedSeconds < PDOctoTransformRules::LateFXSeconds)
	{
		PDOctoFX::SpawnAtLocation(this, Config.TransformFX.System, FindFXGround(Octo->GetActorLocation()),
			FRotator(0.0f, Octo->GetActorRotation().Yaw, 0.0f), Config.TransformFX.Scale);
		PDOctoFX::SpawnAtLocation(this, Config.TransformRoarFX.System, FindFXGround(Octo->GetActorLocation()),
			FRotator(0.0f, Octo->GetActorRotation().Yaw, 0.0f), Config.TransformRoarFX.Scale);
		PDOctoFX::PlayCameraShake(this, Config.TransformShake, Octo->GetActorLocation());
		PlayOctoSounds(Config.TransformSounds, Octo->GetActorLocation(), Octo->GetRootComponent());
	}
	PlayWindupClips(EClipSet::Transform, Config.TransformSeconds, ElapsedSeconds);
}
