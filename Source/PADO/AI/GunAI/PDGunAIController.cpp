#include "PDGunAIController.h"

#include "PDGunAICharacter.h"
#include "PADO/AI/PDAIAim.h"
#include "PADO/AI/Components/PDAITargetSensingComponent.h"
#include "PADO/AI/Components/PDAIWeaponControlComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PADO/Character/PDHealthComponent.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "Components/StateTreeComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "StateTree.h"
#include "CoreGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDGunAI, Log, All);

namespace PDGunAI
{
	/** 판단 주기. 이동·포탑 입력은 매 프레임 준다. */
	constexpr float DecisionStepSeconds = 0.1f;
}

APDGunAIController::APDGunAIController()
{
	// AAIController::Tick이 Focus를 ControlRotation에 반영하고, 자식이 매 프레임 이동·조준 입력을 준다.
	PrimaryActorTick.bCanEverTick = true;
	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerception"));
	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("Sight"));
	SightConfig->SetMaxAge(1.0f);
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	HearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("Hearing"));
	HearingConfig->SetMaxAge(1.0f);
	HearingConfig->DetectionByAffiliation.bDetectEnemies = true;
	HearingConfig->DetectionByAffiliation.bDetectFriendlies = true;
	HearingConfig->DetectionByAffiliation.bDetectNeutrals = true;
	Perception->ConfigureSense(*SightConfig);
	Perception->ConfigureSense(*HearingConfig);
	Perception->SetDominantSense(SightConfig->GetSenseImplementation());
	TargetSensing = CreateDefaultSubobject<UPDAITargetSensingComponent>(TEXT("TargetSensing"));
	StateTreeAI = CreateDefaultSubobject<UStateTreeComponent>(TEXT("StateTreeAI"));
	StateTreeAI->SetStartLogicAutomatically(false);
}

// ---------------------------------------------------------------------------
// 빙의·정지

void APDGunAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	GunBody = Cast<APDGunAICharacter>(InPawn);
	if (!HasAuthority() || !GunBody.IsValid()) return;

	// 지각은 교전 중 시야 한계까지 받는다. 평상시 발견은 자식 판단이 DetectionRange로 따로 제한한다.
	SightConfig->SightRadius = FMath::Max(DetectionRange, CombatSightRange);
	SightConfig->LoseSightRadius = SightConfig->SightRadius + 500.0f;
	SightConfig->PeripheralVisionAngleDegrees = SightHalfAngle;
	HearingConfig->HearingRange = HearingRange;
	Perception->ConfigureSense(*SightConfig);
	Perception->ConfigureSense(*HearingConfig);
	Perception->OnTargetPerceptionUpdated.AddUniqueDynamic(this, &ThisClass::HandleTargetPerceptionUpdated);

	if (UPDHealthComponent* Health = GunBody->GetHealthComponent())
	{
		Health->OnLifeStateChanged.AddUniqueDynamic(this, &ThisClass::HandleLifeStateChanged);
	}
	if (const UPDAbilitySystemComponent* ASC = GunBody->GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
		}
	}
	bBehaviorStopped = false;
	ClearTransitionSignals();
	StateTreeStepElapsed = 0.0f;
	BeginInitialBehavior();
#if WITH_DEV_AUTOMATION_TESTS
	if (bSkipStateTreeStartForTests) return;
#endif
	UStateTree* Tree = StateTreeAsset.LoadSynchronous();
	if (!Tree)
	{
		UE_LOG(LogPDGunAI, Error, TEXT("%s: StateTree %s could not be loaded. The AI will not act."),
			*GetName(), *StateTreeAsset.ToString());
		return;
	}
	StateTreeAI->SetStateTree(Tree);
	StateTreeAI->StartLogic();
}

void APDGunAIController::OnUnPossess()
{
	StopBehavior();
	Super::OnUnPossess();
}

void APDGunAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopBehavior();
	Super::EndPlay(EndPlayReason);
}

void APDGunAIController::StopBehavior()
{
	if (bBehaviorStopped) return;
	bBehaviorStopped = true;
	OnBehaviorStopped();
	StateTreeAI->StopLogic(TEXT("Gun AI stopped"));
	Perception->OnTargetPerceptionUpdated.RemoveDynamic(this, &ThisClass::HandleTargetPerceptionUpdated);
	if (APDGunAICharacter* Body = GunBody.Get())
	{
		if (UPDHealthComponent* Health = Body->GetHealthComponent())
		{
			Health->OnLifeStateChanged.RemoveDynamic(this, &ThisClass::HandleLifeStateChanged);
		}
		if (const UPDAbilitySystemComponent* ASC = Body->GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
			{
				HealthSet->OnDamaged.Remove(DamagedHandle);
			}
		}
	}
	DamagedHandle.Reset();
	ClearTransitionSignals();
	ClearTarget();
}

void APDGunAIController::HandleLifeStateChanged(const EPDLifeState PreviousState, const EPDLifeState NewState)
{
	if (NewState == EPDLifeState::Dead) StopBehavior();
}

// ---------------------------------------------------------------------------
// 판단

void APDGunAIController::RunDecisionStep(const float DeltaSeconds)
{
	if (bBehaviorStopped || GFrameCounter == LastStateTreeStepFrame) return;
	LastStateTreeStepFrame = GFrameCounter;
	StateTreeStepElapsed += DeltaSeconds;
	const APDGunAICharacter* Body = GunBody.Get();
	if (StateTreeStepElapsed < PDGunAI::DecisionStepSeconds || !Body) return;
	const float Step = StateTreeStepElapsed;
	StateTreeStepElapsed = 0.0f;
	TArray<AActor*> Seen;
	TargetSensing->CollectVisibleTargets(*this, *Body, *Perception, CurrentTarget.Get(),
		[this](AActor* Candidate) { return IsEligibleTarget(Candidate); }, Seen);
	UpdateDecision(Seen, Step);
}

void APDGunAIController::UpdateDecision(const TArray<AActor*>& VisibleActors, const float StepSeconds)
{
	const APDGunAICharacter* Body = GunBody.Get();
	if (!HasAuthority() || !Body || bBehaviorStopped || !Body->IsAlive()) return;
	BehaviorTime += StepSeconds;
	TArray<AActor*> Eligible;
	for (AActor* Actor : VisibleActors) if (IsEligibleTarget(Actor)) Eligible.Add(Actor);
	UpdateBehavior(Eligible, StepSeconds);
}

void APDGunAIController::ClearTransitionSignals()
{
	bCombatRequested = false;
	CombatRequestTarget.Reset();
	bTargetLostSignal = false;
}

void APDGunAIController::RequestCombat(AActor* Target)
{
	if (!IsEligibleTarget(Target) || (bCombatRequested && IsEligibleTarget(CombatRequestTarget.Get()))) return;
	bCombatRequested = true;
	CombatRequestTarget = Target;
}

// ---------------------------------------------------------------------------
// 표적·조준

bool APDGunAIController::IsEligibleTarget(const AActor* Candidate) const
{
	const APDCharacterBase* Body = Cast<APDCharacterBase>(Candidate);
	// 탈출 완료자는 관전으로 빙의가 풀리고, 접속 종료자는 몸이 사라지거나 컨트롤러를 잃는다. 기절한 플레이어는 쏘지 않는다.
	if (!IsValid(Body) || Body == GetPawn() || !Body->IsPlayerControlled()) return false;
	const UPDHealthComponent* Health = Body->GetHealthComponent();
	return !Health || Health->IsAlive();
}

AActor* APDGunAIController::SelectNearestTarget(const TArray<AActor*>& Candidates) const
{
	return GunBody.IsValid() ? TargetSensing->SelectNearestTarget(*GunBody, Candidates,
		[this](AActor* Candidate) { return IsEligibleTarget(Candidate); }, false) : nullptr;
}

void APDGunAIController::SwitchTarget(AActor* Target)
{
	if (!Target || CurrentTarget.Get() == Target) return;
	// 다른 표적의 조준·사격 묶음을 이어 쓰지 않는다. 능력은 다음 판단에서 새 표적으로 다시 시작한다.
	StopAttack();
	CurrentTarget = Target;
	TargetSeenTime = BehaviorTime;
	// 보이지 않는 공격자는 피격 순간 위치부터 찾는다.
	TargetSensing->RememberVisibleTarget(*Target);
	SetFocus(Target);
}

void APDGunAIController::ClearTarget()
{
	StopAttack();
	CurrentTarget.Reset();
	bTargetVisible = false;
	ClearFocus(EAIFocusPriority::Gameplay);
}

void APDGunAIController::StopAttack()
{
	ClearShotAim();
	if (APDGunAICharacter* Body = GunBody.Get())
	{
		if (UPDAIWeaponControlComponent* Control = Body->GetWeaponControlComponent())
		{
			Control->CancelAttackAbility(Body->GetAttackAbilityClass());
		}
	}
}

bool APDGunAIController::CanShootTarget(FName* OutBone) const
{
	const AActor* Target = CurrentTarget.Get();
	const APDGunAICharacter* Body = GunBody.Get();
	UWorld* World = GetWorld();
	if (OutBone) *OutBone = NAME_None;
	if (!Target || !bTargetVisible || !Body || !World) return false;
	FVector Eye;
	FRotator EyeRotation;
	Body->GetActorEyesViewPoint(Eye, EyeRotation);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDGunAIFiringLine), true, Body);
	TArray<AActor*> Attached;
	Body->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	return PDAIAim::SelectReachableBone(*Target, [&](const FVector& Point)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Eye, Point, PDCollisionChannel::Weapon, Params)) return true;
		const AActor* HitActor = Hit.GetActor();
		return HitActor == Target || (HitActor && HitActor->IsOwnedBy(Target));
	}, OutBone);
}

bool APDGunAIController::IsFacingCurrentTarget(const float MaxErrorDegrees) const
{
	const AActor* Target = CurrentTarget.Get();
	const APawn* Body = GetPawn();
	if (!Target || !Body) return false;
	FVector ToTarget = Target->GetActorLocation() - Body->GetActorLocation();
	ToTarget.Z = 0.0;
	if (ToTarget.IsNearlyZero()) return true;
	FVector Forward = Body->GetActorForwardVector();
	Forward.Z = 0.0;
	return FVector::DotProduct(ToTarget.GetSafeNormal(), Forward.GetSafeNormal())
		>= FMath::Cos(FMath::DegreesToRadians(MaxErrorDegrees));
}

void APDGunAIController::SetShotAim(const float SpreadHalfAngleDegrees, const FName Bone)
{
	ShotAimTarget = CurrentTarget;
	ShotAimBone = Bone;
	ShotSpreadHalfAngle = FMath::Clamp(SpreadHalfAngleDegrees, 0.0f, 45.0f);
}

void APDGunAIController::ClearShotAim()
{
	ShotAimTarget.Reset();
	ShotAimBone = NAME_None;
	ShotSpreadHalfAngle = 0.0f;
}

FRotator APDGunAIController::ComputeShotRotation(const FVector& Origin, const FRotator& EyeRotation, const AActor& Target) const
{
	return (PDAIAim::GetPoint(Target, ShotAimBone) - Origin).Rotation();
}

void APDGunAIController::GetPlayerViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	Super::GetPlayerViewPoint(OutLocation, OutRotation);
	const AActor* Target = ShotAimTarget.Get();
	if (!Target) return;
	// 사격 판정은 발마다 이 시점을 읽는다. 추가 퍼짐은 발마다 새로 뽑는다.
	OutRotation = ComputeShotRotation(OutLocation, OutRotation, *Target);
	if (ShotSpreadHalfAngle > 0.0f)
	{
		OutRotation = FMath::VRandCone(OutRotation.Vector(), FMath::DegreesToRadians(ShotSpreadHalfAngle)).Rotation();
	}
}

FVector APDGunAIController::GetFocalPointOnActor(const AActor* Actor) const
{
	// 몸과 총이 실제로 겨누는 부위를 본다(ABP는 복제된 조준 높이를 읽는다).
	if (Actor && Actor == CurrentTarget.Get())
		return PDAIAim::GetPoint(*Actor, Actor == ShotAimTarget.Get() ? ShotAimBone : NAME_None);
	return Super::GetFocalPointOnActor(Actor);
}

// ---------------------------------------------------------------------------
// 감각·피격

void APDGunAIController::HandleTargetPerceptionUpdated(AActor* Actor, const FAIStimulus Stimulus)
{
	if (!HasAuthority() || bBehaviorStopped) return;
	if (Stimulus.Type != UAISense::GetSenseID<UAISense_Hearing>() || !Stimulus.WasSuccessfullySensed()) return;
	// 동료 총성 등 비적대 소음은 무시한다. 소음 주체는 사격·이동한 플레이어 몸이다.
	if (!IsEligibleTarget(Actor)) return;
	TargetSensing->RememberNoise(Stimulus.StimulusLocation);
}

void APDGunAIController::HandleDamaged(const FPDDamageEvent& Event)
{
	if (!HasAuthority() || !GunBody.IsValid() || bBehaviorStopped || Event.Damage <= 0.0f || Event.NewHealth <= 0.0f) return;
	const APlayerState* InstigatorState = Cast<APlayerState>(Event.Instigator);
	AActor* Attacker = InstigatorState ? InstigatorState->GetPawn() : Event.Instigator;
	if (!IsEligibleTarget(Attacker) && Event.EffectCauser) Attacker = Event.EffectCauser->GetOwner();
	if (!IsEligibleTarget(Attacker)) return;
	// 교전 밖 피격은 공격자와 교전한다. 보이지 않으면 교전 첫 판단 뒤 유예가 지나 피격 순간 위치부터 찾는다.
	if (!IsInCombat())
	{
		RequestCombat(Attacker);
	}
	else if (!CurrentTarget.IsValid())
	{
		SwitchTarget(Attacker);
	}
}
