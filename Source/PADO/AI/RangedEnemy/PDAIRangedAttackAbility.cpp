#include "PDAIRangedAttackAbility.h"
#include "PDRangedEnemy.h"
#include "PDRangedEnemyController.h"
#include "PDRangedPositionQuery.h"
#include "PADO/AI/PDAIAim.h"
#include "PADO/AI/Noise/PDAIShotReconstruction.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Component/PDWeaponMagazineComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "Engine/World.h"
#include "Perception/AISense_Hearing.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDAIRangedAttack, Log, All);

namespace
{
	float RandomIn(const FVector2D& Range)
	{
		return FMath::FRandRange(FMath::Min(Range.X, Range.Y), FMath::Max(Range.X, Range.Y));
	}

	int32 RandomIn(const FIntPoint& Range)
	{
		return FMath::RandRange(FMath::Max(1, FMath::Min(Range.X, Range.Y)), FMath::Max(1, FMath::Max(Range.X, Range.Y)));
	}
}

UPDAIRangedAttackAbility::UPDAIRangedAttackAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	FRichCurve* Reaction = ReactionSecondsByDistance.GetRichCurve();
	Reaction->AddKey(0.0f, 0.18f);
	Reaction->AddKey(1500.0f, 0.3f);
	Reaction->AddKey(3000.0f, 0.45f);
	Reaction->AddKey(6000.0f, 0.65f);
	FRichCurve* Floor = AimErrorFloorByDistance.GetRichCurve();
	Floor->AddKey(0.0f, 0.6f);
	Floor->AddKey(1500.0f, 0.9f);
	Floor->AddKey(3000.0f, 1.25f);
	Floor->AddKey(6000.0f, 1.8f);

	// 바짝 붙은 거리는 짧게 끊어 쏘고 길게 쉰다. 붙기만 하면 쉬지 않고 쏟아붓지 않게 반격할 틈을 남긴다.
	FPDAIFireCadence PointBlank;
	PointBlank.MaxDistance = 300.0f;
	PointBlank.ShotsPerBurst = FIntPoint(2, 4);
	PointBlank.PauseSeconds = FVector2D(0.5, 1.0);
	PointBlank.SemiAutoGapSeconds = FVector2D(0.12, 0.25);
	FPDAIFireCadence Close;
	Close.MaxDistance = 1000.0f;
	Close.ShotsPerBurst = FIntPoint(4, 9);
	Close.PauseSeconds = FVector2D(0.15, 0.45);
	Close.SemiAutoGapSeconds = FVector2D(0.08, 0.2);
	FPDAIFireCadence Mid;
	Mid.MaxDistance = 2500.0f;
	Mid.ShotsPerBurst = FIntPoint(2, 5);
	Mid.PauseSeconds = FVector2D(0.35, 0.9);
	Mid.SemiAutoGapSeconds = FVector2D(0.15, 0.35);
	FPDAIFireCadence Far;
	Far.MaxDistance = 100000.0f;
	Far.ShotsPerBurst = FIntPoint(1, 2);
	Far.PauseSeconds = FVector2D(0.6, 1.4);
	Far.SemiAutoGapSeconds = FVector2D(0.3, 0.6);
	Cadences = {PointBlank, Close, Mid, Far};
	SuppressCadence.MaxDistance = 100000.0f;
	SuppressCadence.ShotsPerBurst = FIntPoint(2, 4);
	SuppressCadence.PauseSeconds = FVector2D(0.8, 1.6);
	SuppressCadence.SemiAutoGapSeconds = FVector2D(0.2, 0.4);
}

void UPDAIRangedAttackAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	APDRangedEnemy* Enemy = ActorInfo ? Cast<APDRangedEnemy>(ActorInfo->AvatarActor.Get()) : nullptr;
	if (!ActorInfo || !ActorInfo->IsNetAuthority() || !Enemy)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	ShotHeldItems = Enemy->GetHeldItemComponent();
	WeaponControlComponent = Enemy->GetAIWeaponControl();
	if (UPDHeldItemComponent* HeldItems = ShotHeldItems.Get())
	{
		ShotFiredHandle = HeldItems->OnLocalShotFired.AddUObject(this, &UPDAIRangedAttackAbility::HandleLocalShotFired);
	}
	LastThinkTime = GetWorld()->GetTimeSeconds();
	WobblePhase = FMath::FRandRange(0.0f, 2.0f * PI);
	WobbleSpeed = FMath::FRandRange(2.0f, 4.0f);
	AimError = InitialAimErrorDegrees;
	// 여러 적의 생각 주기가 같은 프레임에 몰리지 않게 첫 호출을 흔든다.
	GetWorld()->GetTimerManager().SetTimer(ThinkTimer, this, &UPDAIRangedAttackAbility::Think,
		FMath::Max(0.02f, ThinkIntervalSeconds), true, FMath::FRandRange(0.0f, ThinkIntervalSeconds));
}

void UPDAIRangedAttackAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ThinkTimer);
	Release();
	if (const APawn* Enemy = Cast<APawn>(GetAvatarActorFromActorInfo()))
	{
		if (APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(Enemy->GetController()))
		{
			Controller->ClearShotAim();
			Controller->SetShotCheckActive(false);
		}
	}
	if (UPDHeldItemComponent* HeldItems = ShotHeldItems.Get()) HeldItems->OnLocalShotFired.Remove(ShotFiredHandle);
	ShotFiredHandle.Reset();
	ShotHeldItems.Reset();
	WeaponControlComponent.Reset();
	TrackedTarget.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

const UPDFireActionDefinition* UPDAIRangedAttackAbility::GetFireDefinition() const
{
	const UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	const APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDItemDefinition* Definition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
	return Definition ? Cast<UPDFireActionDefinition>(Definition->UseAction) : nullptr;
}

float UPDAIRangedAttackAbility::GetWeaponShotInterval() const
{
	const UPDFireActionDefinition* Fire = GetFireDefinition();
	return Fire ? FMath::Max(Fire->ShotInterval, UPDFireActionDefinition::MinimumShotInterval) : 0.1f;
}

const FPDAIFireCadence& UPDAIRangedAttackAbility::GetCadence(const float Distance) const
{
	static const FPDAIFireCadence Default;
	for (const FPDAIFireCadence& Cadence : Cadences)
	{
		if (Distance <= Cadence.MaxDistance) return Cadence;
	}
	return Cadences.IsEmpty() ? Default : Cadences.Last();
}

float UPDAIRangedAttackAbility::EvalCurve(const FRuntimeFloatCurve& Curve, const float Distance, const float Fallback) const
{
	const FRichCurve* Rich = Curve.GetRichCurveConst();
	return Rich && !Rich->IsEmpty() ? Rich->Eval(Distance) : Fallback;
}

void UPDAIRangedAttackAbility::Think()
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo());
	APDRangedEnemyController* Controller = Enemy ? Cast<APDRangedEnemyController>(Enemy->GetController()) : nullptr;
	if (!IsActive() || !Enemy || !Enemy->IsAlive() || !Controller)
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float DeltaSeconds = static_cast<float>(FMath::Clamp(Now - LastThinkTime, 0.0, 0.5));
	LastThinkTime = Now;
	UpdateAim(*Enemy, *Controller, DeltaSeconds);
	if (HandleAmmo(*Controller))
	{
		Release();
		return;
	}
	UpdateTrigger(*Enemy, *Controller);
}

void UPDAIRangedAttackAbility::UpdateAim(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller, const float DeltaSeconds)
{
	const FPDRangedSituation& S = Controller.GetSituation();
	const FPDRangedFireOrder& Order = Controller.GetFireOrder();
	AActor* Target = S.bThreatSpotted ? S.Threat.Get() : nullptr;
	FVector Eye;
	FRotator EyeRotation;
	Enemy.GetActorEyesViewPoint(Eye, EyeRotation);
	const double Now = GetWorld()->GetTimeSeconds();
	// 겨누던 자리를 기억한다. 표적이 나타나면 판단이 같은 프레임에 교전 지시로 바꾸므로, 지시만 보면 놓친다.
	if (Order.Mode == EPDRangedFireMode::Ambush)
	{
		AmbushPoint = Order.AimPoint;
		LastAmbushTime = Now;
	}

	// 어디를 겨누는가: 보이는 위협의 맞힐 수 있는 부위, 아니면 지시받은 점.
	bool bHasAimPoint = true;
	FVector AimPoint = FVector::ZeroVector;
	if (Target) AimPoint = PDAIAim::GetPoint(*Target, S.FireLineBone);
	else if (Order.Mode == EPDRangedFireMode::Ambush || Order.Mode == EPDRangedFireMode::Suppress) AimPoint = Order.AimPoint;
	else bHasAimPoint = false;

	if (Target != TrackedTarget.Get())
	{
		if (Target)
		{
			const FVector NewDirection = (AimPoint - Eye).GetSafeNormal();
			const float TurnDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(LastAimDirection, NewDirection), -1.0f, 1.0f)));
			const float Distance = FVector::Dist(Eye, AimPoint);
			float Reaction = EvalCurve(ReactionSecondsByDistance, Distance, 0.3f)
				* FMath::FRandRange(1.0f - ReactionRandomness, 1.0f + ReactionRandomness);
			const bool bAmbushed = LastAmbushTime >= 0.0 && Now - LastAmbushTime <= 0.6
				&& FVector::DistSquared(Target->GetActorLocation(), AmbushPoint) <= FMath::Square(AmbushRadius + 100.0f);
			if (bAmbushed)
			{
				// 겨누던 자리로 나왔다. 이미 총구가 그쪽이라 짧게 반응하고 오차도 작다.
				Reaction = RandomIn(AmbushReactionSeconds);
				AimError = FMath::Min(AimError, EvalCurve(AimErrorFloorByDistance, Distance, 1.0f) * 2.0f);
			}
			else
			{
				if (!bHadThreat) Reaction += SurpriseReactionSeconds;
				else if (LastLostTime >= 0.0 && Now - LastLostTime < 3.0) Reaction *= ReacquireReactionScale;
				AimError = FMath::Max(AimError, FMath::Min(MaxAimErrorDegrees, InitialAimErrorDegrees + TurnDegrees * TurnErrorPerDegree));
			}
			ReactionReadyTime = Now + Reaction;
			LastTargetDirection = NewDirection;
		}
		else
		{
			LastLostTime = Now;
		}
		TrackedTarget = Target;
	}
	bHadThreat = S.bHasThreat;

	if (!bHasAimPoint)
	{
		Controller.ClearShotAim();
		AimError = FMath::Min(MaxAimErrorDegrees, AimError + DeltaSeconds * 2.0f);
		return;
	}

	LastAimPoint = AimPoint;
	// 오차의 바닥값: 거리, 내 움직임, 표적의 각속도, 피격 흔들림.
	const float Distance = FVector::Dist(Eye, AimPoint);
	const FVector Direction = (AimPoint - Eye).GetSafeNormal();
	// 보이는 표적 없이 겨눌 곳(제압·매복 지점)이 바뀌어도 그만큼 다시 겨눠야 한다.
	if (!Target)
	{
		const float TurnDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(LastAimDirection, Direction), -1.0f, 1.0f)));
		if (TurnDegrees > 5.0f)
		{
			AimError = FMath::Max(AimError, FMath::Min(MaxAimErrorDegrees, InitialAimErrorDegrees + TurnDegrees * TurnErrorPerDegree));
		}
	}
	float AngularSpeed = 0.0f;
	if (Target && DeltaSeconds > KINDA_SMALL_NUMBER)
	{
		const float Swept = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(LastTargetDirection, Direction), -1.0f, 1.0f)));
		AngularSpeed = Swept / DeltaSeconds;
	}
	LastTargetDirection = Direction;
	const float Floor = EvalCurve(AimErrorFloorByDistance, Distance, 1.0f)
		+ SelfMoveErrorDegrees * Enemy.GetVelocity().Size2D() / 400.0f
		+ TargetAngularSpeedErrorScale * AngularSpeed
		+ Enemy.GetHitAimPunchSpreadDegrees();
	if (AimError > Floor) AimError = Floor + (AimError - Floor) * FMath::Exp(-DeltaSeconds / FMath::Max(SettleSeconds, 0.05f));
	else AimError = Floor;
	AimError = FMath::Min(AimError, MaxAimErrorDegrees);

	// 오차는 매 발 무작위가 아니라 천천히 도는 흔들림이다(사람 손처럼 한쪽으로 쏠렸다 돌아온다).
	WobblePhase += DeltaSeconds * WobbleSpeed;
	const FRotator Offset(AimError * 0.6f * FMath::Sin(WobblePhase * 1.3f), AimError * FMath::Cos(WobblePhase), 0.0f);
	Controller.SetShotAim(AimPoint, Offset);
	LastAimDirection = Direction;
}

bool UPDAIRangedAttackAbility::HandleAmmo(APDRangedEnemyController& Controller)
{
	UPDAIWeaponControlComponent* Weapon = WeaponControlComponent.Get();
	if (!Weapon || !IsValid(Weapon->GetHeldWeapon())) return true;
	UPDWeaponMagazineComponent* Magazine = Weapon->GetHeldMagazine();
	if (!Magazine) return false;
	if (Magazine->IsReloading()) return true;
	const double Now = GetWorld()->GetTimeSeconds();
	if (Magazine->GetCurrentMagazineAmmo() <= 0)
	{
		if (Now >= NextReloadTryTime)
		{
			NextReloadTryTime = Now + ReloadRetrySeconds;
			const EPDAIWeaponReadiness Readiness = Weapon->EnsureLoaded();
			if (Readiness == EPDAIWeaponReadiness::ReloadRejected)
			{
				UE_LOG(LogPDAIRangedAttack, Verbose, TEXT("%s: 재장전이 거부됐습니다. %.1f초 뒤 다시 시도합니다."),
					*GetNameSafe(GetAvatarActorFromActorInfo()), ReloadRetrySeconds);
			}
		}
		return Magazine->GetCurrentMagazineAmmo() <= 0;
	}
	// 조용할 때 탄이 적으면 미리 채운다(보이는 적 앞에서 빈 탄창을 들지 않게).
	const FPDRangedSituation& S = Controller.GetSituation();
	const float Ratio = Magazine->GetMagazineCapacity() > 0 ? static_cast<float>(Magazine->GetCurrentMagazineAmmo()) / Magazine->GetMagazineCapacity() : 1.0f;
	const bool bQuiet = !S.bThreatSpotted && S.SinceShotAt > TacticalReloadQuietSeconds && S.SinceThreatSeen > TacticalReloadQuietSeconds;
	if (bQuiet && Ratio < TacticalReloadBelowRatio && Now >= NextReloadTryTime && !bTriggerHeld)
	{
		NextReloadTryTime = Now + ReloadRetrySeconds;
		Weapon->TryReload();
		return Magazine->IsReloading();
	}
	return false;
}

void UPDAIRangedAttackAbility::UpdateTrigger(APDRangedEnemy& Enemy, APDRangedEnemyController& Controller)
{
	const FPDRangedSituation& S = Controller.GetSituation();
	const FPDRangedFireOrder& Order = Controller.GetFireOrder();
	const double Now = GetWorld()->GetTimeSeconds();
	const AActor* Target = S.bThreatSpotted ? S.Threat.Get() : nullptr;

	bool bWantFire = false;
	bool bSuppress = false;
	float Distance = 0.0f;
	switch (Order.Mode)
	{
	case EPDRangedFireMode::Engage:
	case EPDRangedFireMode::Ambush:
		bWantFire = Target && S.bHasFireLine && Now >= ReactionReadyTime;
		Distance = S.ThreatDistance;
		break;
	case EPDRangedFireMode::Suppress:
		bWantFire = true;
		bSuppress = !Target;
		Distance = FVector::Dist(Enemy.GetActorLocation(), Order.AimPoint);
		if (Target) bWantFire = S.bHasFireLine && Now >= ReactionReadyTime;
		if (bWantFire)
		{
			// 사선 가까이 아군이 있으면 쏘지 않는다(제압 사격 행동이 각이 나오는 자리로 옮긴다).
			FVector Eye;
			FRotator EyeRotation;
			Enemy.GetActorEyesViewPoint(Eye, EyeRotation);
			if (IsAllyInFireLine(Enemy, Eye, LastAimPoint, S.Threat.Get())) bWantFire = false;
		}
		break;
	default:
		break;
	}
	if (bWantFire && !Order.bAllowWhileMoving && Enemy.GetVelocity().Size2D() > 50.0f) bWantFire = false;
	if (!Enemy.IsCombatAiming()) AimingSince = -1.0;
	else if (AimingSince < 0.0) AimingSince = Now;
	// 보이는 위협을 맞히려고 쏠 때는 총알이 실제로 닿는지(총구 앞 엄폐물 포함) 본다. 제압 사격(보이지 않는 곳)은 보지 않는다.
	const bool bAimedShot = Target && Order.Mode != EPDRangedFireMode::HoldFire;
	// 바짝 붙은 보이는 표적은 막쏘기: 몸이 덜 돌아도, 덜 겨눠도 쏜다. 사선·총구 막힘 검사는 그대로다.
	const bool bPointBlank = bAimedShot && S.ThreatDistance <= PointBlankSnapDistance;
	ActiveFacingToleranceDegrees = bPointBlank ? FMath::Max(PointBlankFacingToleranceDegrees, FireFacingToleranceDegrees) : FireFacingToleranceDegrees;
	const bool bCheckShot = bAimedShot && IsSettledToFire(Enemy, Now);
	Controller.SetShotCheckActive(bCheckShot);
	if (bWantFire && bCheckShot && !PDAIShotReconstruction::CanShotReach(Enemy, *Target, LastAimPoint)) bWantFire = false;
	// 총을 들어 올렸고 몸이 쏠 곳을 향했을 때만 쏜다.
	if (bWantFire && !IsReadyToFire(Enemy, Now)) bWantFire = false;
	// 아직 덜 겨눴으면 기다린다. 가까우면 덜 겨눠도 쏜다.
	const float Threshold = FMath::Lerp(FireErrorThresholdNear, FireErrorThresholdFar, FMath::Clamp((Distance - 300.0f) / 3700.0f, 0.0f, 1.0f));
	if (bWantFire && !bPointBlank && AimError > Threshold) bWantFire = false;

	if (!bWantFire)
	{
		if (bTriggerHeld)
		{
			Release();
			BurstShotsRemaining = 0;
			NextBurstTime = Now + FMath::FRandRange(0.1f, 0.3f);
			// 끊긴 점사도 한 묶음이다. 다음 묶음은 새 부위를 겨눈다.
			Controller.ReleaseFireBone();
		}
		return;
	}
	if (bTriggerHeld)
	{
		// 단발 무기는 발마다 다시 당긴다.
		if (bSemiAuto && BurstShotsRemaining > 0 && Now >= NextSemiShotTime) { Release(); Press(); }
		return;
	}
	if (BurstShotsRemaining > 0 && bSemiAuto && Now >= NextSemiShotTime)
	{
		Press();
		return;
	}
	if (Now < NextBurstTime) return;
	StartBurst(Distance, bSuppress);
}

const FPDAllyLineClearance& UPDAIRangedAttackAbility::GetAllyLineClearanceFor(const APDRangedEnemy& Enemy)
{
	static const FPDAllyLineClearance Default;
	const UClass* Class = Enemy.GetAttackAbilityClass().Get();
	const UPDAIRangedAttackAbility* Ability = Class ? Cast<UPDAIRangedAttackAbility>(Class->GetDefaultObject()) : nullptr;
	return Ability ? Ability->AllyLineClearance : Default;
}

bool UPDAIRangedAttackAbility::IsAllyInFireLine(const APDRangedEnemy& Enemy, const FVector& Eye, const FVector& Point, const AActor* Threat)
{
	TArray<FVector> Friends;
	PDRangedPositionQuery::GatherFriendlyLinePoints(Enemy, Threat, Friends);
	const FPDAllyLineClearance& Clearance = GetAllyLineClearanceFor(Enemy);
	return PDRangedPositionQuery::IsLineNearPoints(Eye, Point, Friends, Clearance.Clearance, Clearance.ClearancePerMeter, Clearance.Overshoot);
}

bool UPDAIRangedAttackAbility::IsReadyToFire(APDRangedEnemy& Enemy, const double Now)
{
	if (!Enemy.IsCombatAiming())
	{
		// 쏘려는데 총을 내리고 있다. 들어 올리고, 올리는 동안은 쏘지 않는다.
		Enemy.SetCombatAiming(true);
		AimingSince = Now;
		return false;
	}
	if (AimingSince >= 0.0 && Now - AimingSince < RaiseWeaponSeconds) return false;
	return IsFacingAim(Enemy);
}

bool UPDAIRangedAttackAbility::IsSettledToFire(const APDRangedEnemy& Enemy, const double Now) const
{
	return Enemy.IsCombatAiming() && AimingSince >= 0.0 && Now - AimingSince >= RaiseWeaponSeconds && IsFacingAim(Enemy);
}

bool UPDAIRangedAttackAbility::IsFacingAim(const APDRangedEnemy& Enemy) const
{
	// 총알 방향(눈 → 조준점)과 몸이 향한 방향이 크게 다르면 아직 돌아서는 중이다.
	const FVector Forward = Enemy.GetActorForwardVector().GetSafeNormal2D();
	const FVector AimDirection = LastAimDirection.GetSafeNormal2D();
	if (Forward.IsNearlyZero() || AimDirection.IsNearlyZero()) return true;
	const float FacingDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Forward, AimDirection), -1.0f, 1.0f)));
	return FacingDegrees <= ActiveFacingToleranceDegrees;
}

void UPDAIRangedAttackAbility::StartBurst(const float Distance, const bool bSuppress)
{
	const FPDAIFireCadence& Cadence = bSuppress ? SuppressCadence : GetCadence(Distance);
	const UPDFireActionDefinition* Fire = GetFireDefinition();
	if (!Fire) return;
	bSemiAuto = Fire->FireMode != EPDFireMode::Automatic;
	BurstShotsRemaining = RandomIn(Cadence.ShotsPerBurst);
	// 점사 무기는 한 번 당기면 정해진 발 수가 나간다. 그보다 짧게 끊지 않는다.
	if (Fire->FireMode == EPDFireMode::Burst) BurstShotsRemaining = FMath::Max(BurstShotsRemaining, Fire->BurstCount);
	Press();
}

void UPDAIRangedAttackAbility::Press()
{
	UPDAIWeaponControlComponent* Weapon = WeaponControlComponent.Get();
	if (!Weapon) return;
	// 첫 발은 Press 안에서 바로 나갈 수 있다. 발 처리 상태를 먼저 맞춘 뒤 누른다.
	bTriggerHeld = true;
	bPressingTrigger = true;
	const bool bPressed = Weapon->PressTrigger();
	bPressingTrigger = false;
	if (!bPressed)
	{
		bTriggerHeld = false;
		BurstShotsRemaining = 0;
		NextBurstTime = GetWorld()->GetTimeSeconds() + 0.5f;
		return;
	}
	if (bReleaseAfterPress)
	{
		bReleaseAfterPress = false;
		Release();
	}
}

void UPDAIRangedAttackAbility::Release()
{
	if (UPDAIWeaponControlComponent* Weapon = WeaponControlComponent.Get())
	{
		if (bTriggerHeld) Weapon->ReleaseTrigger();
	}
	bTriggerHeld = false;
	bReleaseAfterPress = false;
}

void UPDAIRangedAttackAbility::HandleLocalShotFired(APDWorldItemActor* Item)
{
	APDRangedEnemy* Enemy = Cast<APDRangedEnemy>(GetAvatarActorFromActorInfo());
	UPDHeldItemComponent* HeldItems = ShotHeldItems.Get();
	if (!Enemy || !HeldItems || Item != HeldItems->GetHeldItem()) return;
	Enemy->NotifyShotFired();
	FVector ViewLocation;
	FRotator ViewRotation;
	Enemy->GetActorEyesViewPoint(ViewLocation, ViewRotation);
	UAISense_Hearing::ReportNoiseEvent(Enemy, ViewLocation, 1.0f, Enemy, 1000.0f, TEXT("EnemyShot"));
	// 가까운 동료가 총성을 듣고 잠시 뒤 내가 아는 위협을 전해 받는다(간격은 컨트롤러가 묶는다).
	if (APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(Enemy->GetController())) Controller->NotifyAlliesOfOwnShot();

	AimError = FMath::Min(MaxAimErrorDegrees, AimError + RecoilErrorPerShot);
	--BurstShotsRemaining;
	const double Now = GetWorld()->GetTimeSeconds();
	const UPDWeaponMagazineComponent* Magazine = WeaponControlComponent.IsValid() ? WeaponControlComponent->GetHeldMagazine() : nullptr;
	// 발사 알림은 탄약 소비보다 먼저 온다. 이 발로 탄창이 비면 묶음을 끝낸다.
	const bool bEmptyAfterShot = Magazine && Magazine->GetCurrentMagazineAmmo() <= 1;
	APDRangedEnemyController* Controller = Cast<APDRangedEnemyController>(Enemy->GetController());
	const float Distance = Controller ? Controller->GetSituation().ThreatDistance : 1000.0f;
	const bool bSuppress = Controller && Controller->GetFireOrder().Mode == EPDRangedFireMode::Suppress && !Controller->GetSituation().bThreatSpotted;
	const FPDAIFireCadence& Cadence = bSuppress ? SuppressCadence : GetCadence(Distance);
	if (BurstShotsRemaining <= 0 || bEmptyAfterShot)
	{
		BurstShotsRemaining = 0;
		NextBurstTime = Now + RandomIn(Cadence.PauseSeconds);
		// 묶음이 끝났다. 부위를 바꾸면 조준점이 옮겨 가 오차가 오르는데, 쉬는 동안 그만큼 다시 겨눈다.
		if (Controller) Controller->ReleaseFireBone();
		// Press 안에서 나간 첫 발이면 Press가 끝난 뒤 놓는다.
		if (bPressingTrigger) bReleaseAfterPress = true;
		else Release();
		return;
	}
	if (bSemiAuto)
	{
		NextSemiShotTime = Now + FMath::Max(GetWeaponShotInterval(), RandomIn(Cadence.SemiAutoGapSeconds));
	}
}
