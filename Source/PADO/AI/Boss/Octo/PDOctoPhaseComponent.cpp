#include "PDOctoPhaseComponent.h"

#include "PDOcto.h"
#include "PDOctoAIController.h"
#include "PDOctoAttackComponent.h"
#include "PDOctoConfigData.h"
#include "PDOctoFX.h"
#include "PADO/AI/Components/PDAISearchSweepComponent.h"
#include "PADO/AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Particles/ParticleSystemComponent.h"
#include "Net/UnrealNetwork.h"

namespace PDOctoPhaseRules
{
	/** 커진 캡슐이 지금 자리에 들어가지 않을 때 둘레로 찾아보는 방향 수·거리 단계. */
	constexpr int32 SpotDirections = 8;
	constexpr int32 SpotRings = 2;
	constexpr float SpotMargin = 10.0f;
	/** 자리 검사에서 캡슐을 바닥에서 띄우는 높이(바닥 접촉을 막힘으로 보지 않게). */
	constexpr float FloorClearance = 2.0f;
}

UPDOctoPhaseComponent::UPDOctoPhaseComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

APDOcto* UPDOctoPhaseComponent::GetOcto() const
{
	return Cast<APDOcto>(GetOwner());
}

const UPDOctoConfigData& UPDOctoPhaseComponent::GetBaseConfig() const
{
	const APDOcto* Octo = GetOcto();
	return Octo ? Octo->GetBaseConfig() : *GetDefault<UPDOctoConfigData>();
}

float UPDOctoPhaseComponent::GetServerTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? static_cast<float>(GameState->GetServerWorldTimeSeconds()) : (World ? World->GetTimeSeconds() : 0.0f);
}

float UPDOctoPhaseComponent::GetTransformAlpha() const
{
	if (State.Phase == EPDOctoPhase::Phase1) return 0.0f;
	if (State.Phase == EPDOctoPhase::Phase2) return 1.0f;
	return FMath::Clamp((GetServerTime() - State.TransformStartServerTime) / FMath::Max(GetBaseConfig().TransformSeconds, 0.1f), 0.0f, 1.0f);
}

// ---------------------------------------------------------------------------
// 예약 (서버)

void UPDOctoPhaseComponent::HandleDamaged(const FPDDamageEvent& Event)
{
	const APDOcto* Octo = GetOcto();
	const UPDAbilitySystemComponent* ASC = Octo ? Octo->GetPDAbilitySystemComponent() : nullptr;
	const UPDHealthAttributeSet* HealthSet = ASC ? ASC->GetSet<UPDHealthAttributeSet>() : nullptr;
	if (!HealthSet) return;
	CheckTransformThreshold(Event.NewHealth, HealthSet->GetMaxHealth());
}

void UPDOctoPhaseComponent::CheckTransformThreshold(const float NewHealth, const float MaxHealth)
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->HasAuthority() || State.Phase != EPDOctoPhase::Phase1 || bTransformPending || MaxHealth <= 0.0f) return;
	// 같은 피해로 0이 되면 사망이 먼저다(변신을 위해 HP를 남기지 않는다).
	if (NewHealth <= 0.0f || NewHealth > MaxHealth * GetBaseConfig().Phase2HealthRatio) return;
	// 현재 공격은 끝까지 하고, 새 공격·돌진 연계는 시작하지 않는다(패턴 선택·PrepareCombo가 이 값을 본다).
	bTransformPending = true;
}

// ---------------------------------------------------------------------------
// 변신 (서버)

bool UPDOctoPhaseComponent::BeginTransform()
{
	APDOcto* Octo = GetOcto();
	UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	if (!Octo || !Attack || !Octo->HasAuthority() || !Octo->IsAlive() || !bTransformPending
		|| State.Phase != EPDOctoPhase::Phase1 || Attack->IsAttacking()) return false;
	// 남은 판정·돌을 정리한다(엄폐물로 꽂힌 돌 포함).
	Attack->ClearRocks();
	// 커진 캡슐이 들어갈 자리. 없으면 메시만 키운다.
	FVector Spot = Octo->GetActorLocation();
	const bool bGrowCapsule = FindGrowthSpot(Spot);
	if (!Attack->StartTransform()) return false;
	bTransformPending = false;
	TransformStartLocation = Octo->GetActorLocation();
	TransformShift = bGrowCapsule ? FVector(Spot.X - TransformStartLocation.X, Spot.Y - TransformStartLocation.Y, 0.0f) : FVector::ZeroVector;
	AppliedShift = FVector::ZeroVector;
	// 무적(변신 시작부터 끝까지만)과 플레이어 겹침 허용(커지는 몸이 플레이어를 밀지 않게).
	SetImmune(true);
	Attack->SetTransformOverlapGrace(true);
	SetState(EPDOctoPhase::Transforming, bGrowCapsule);
	return true;
}

bool UPDOctoPhaseComponent::TryCompleteTransform()
{
	if (State.Phase == EPDOctoPhase::Phase2) return true;
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->HasAuthority() || State.Phase != EPDOctoPhase::Transforming || GetTransformAlpha() < 1.0f) return false;
	StopTransform();
	return true;
}

bool UPDOctoPhaseComponent::IsResumeWaitOver() const
{
	const UWorld* World = GetWorld();
	return State.Phase == EPDOctoPhase::Phase2 && World && Phase2StartTime >= 0.0
		&& World->GetTimeSeconds() >= Phase2StartTime + GetBaseConfig().TransformResumeSeconds;
}

void UPDOctoPhaseComponent::StopTransform()
{
	APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->HasAuthority() || State.Phase != EPDOctoPhase::Transforming) return;
	// 변신 동작이 남아 있으면(정지로 끝남) 끊는다. 크기는 2페이즈로 바로 맞춘다.
	if (UPDOctoAttackComponent* Attack = Octo->GetAttack())
	{
		if (Attack->GetAttackState().Type == EPDOctoAttackType::Transform) Attack->CancelAttack();
		Attack->SetTransformOverlapGrace(false);
	}
	// 다 커진 크기·옮길 자리까지 맞춘 뒤 2페이즈로 넘어간다(정지로 일찍 끝나도 같은 크기).
	ApplyGrowth(1.0f);
	SetImmune(false);
	Phase2StartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	SetState(EPDOctoPhase::Phase2, State.bGrowCapsule);
}

void UPDOctoPhaseComponent::ResetPhase()
{
	const APDOcto* Octo = GetOcto();
	if (!Octo || !Octo->HasAuthority()) return;
	bTransformPending = false;
	Phase2StartTime = -1.0;
	SetImmune(false);
	if (State.Phase != EPDOctoPhase::Phase1) SetState(EPDOctoPhase::Phase1, true);
}

bool UPDOctoPhaseComponent::FindGrowthSpot(FVector& OutLocation) const
{
	const APDOcto* Octo = GetOcto();
	const UPDOctoAttackComponent* Attack = Octo ? Octo->GetAttack() : nullptr;
	if (!Attack || !bBaseCaptured) return false;
	const float Growth = GetBaseConfig().Phase2GrowthScale;
	const float FinalRadius = BaseCapsuleRadius * Growth;
	const float FinalHalfHeight = BaseCapsuleHalfHeight * Growth;
	const FVector Location = Octo->GetActorLocation();
	const float CurrentHalfHeight = Octo->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	// 발 높이를 지킨 커진 캡슐(바닥 접촉은 막힘으로 보지 않게 살짝 띄운다).
	const auto Fits = [&](const FVector& Point)
	{
		const FVector Center = Point + FVector(0.0f, 0.0f, FinalHalfHeight - CurrentHalfHeight + PDOctoPhaseRules::FloorClearance);
		return !Attack->IsCapsuleBlocked(Center, FinalRadius, FinalHalfHeight);
	};
	if (Fits(Location))
	{
		OutLocation = Location;
		return true;
	}
	// 가까운 빈자리: 커지는 반경만큼씩 둘레를 본다. 구역 안이고 지금 자리에서 막힘 없이 보이는 곳만.
	const float Step = FinalRadius - BaseCapsuleRadius + PDOctoPhaseRules::SpotMargin;
	FCollisionQueryParams LineParams(SCENE_QUERY_STAT(PDOctoGrowthSpot), false, Octo);
	for (int32 Ring = 1; Ring <= PDOctoPhaseRules::SpotRings; ++Ring)
	{
		for (int32 Index = 0; Index < PDOctoPhaseRules::SpotDirections; ++Index)
		{
			const FVector Direction = FRotator(0.0f, 360.0f * Index / PDOctoPhaseRules::SpotDirections, 0.0f).Vector();
			const FVector Candidate = Location + Direction * Step * Ring;
			if (!Octo->IsInsideArena(Candidate)) continue;
			if (GetWorld()->LineTraceTestByChannel(Location, Candidate, ECC_Visibility, LineParams)) continue;
			if (!Fits(Candidate)) continue;
			OutLocation = Candidate;
			return true;
		}
	}
	return false;
}

void UPDOctoPhaseComponent::SetImmune(const bool bImmune)
{
	APDOcto* Octo = GetOcto();
	UPDAbilitySystemComponent* ASC = Octo ? Octo->GetPDAbilitySystemComponent() : nullptr;
	if (!ASC) return;
	// 기존 질의를 먼저 지운다(중복 추가 방지).
	if (ImmunityQueryHandle.IsValid())
	{
		ASC->GameplayEffectApplicationQueries.RemoveAll([this](const FGameplayEffectApplicationQuery& Query)
		{
			return Query.GetHandle() == ImmunityQueryHandle;
		});
		ImmunityQueryHandle.Reset();
	}
	if (!bImmune) return;
	// 옥토 전용 무적: 공용 피해 GE(UPDGE_Damage와 그 파생, BP 파생 포함)의 적용을 거부한다. 공용 코드는 바꾸지 않는다.
	// (면역 GE의 Immunity 컴포넌트가 내부적으로 쓰는 것과 같은 적용 질의이고, 클래스 일치 대신 IsA로 파생까지 막는다.)
	FGameplayEffectApplicationQuery& Query = ASC->GameplayEffectApplicationQueries.AddDefaulted_GetRef();
	Query.BindLambda([](const FActiveGameplayEffectsContainer&, const FGameplayEffectSpec& Spec)
	{
		return !(Spec.Def && Spec.Def->IsA(UPDGE_Damage::StaticClass()));
	});
	ImmunityQueryHandle = Query.GetHandle();
}

// ---------------------------------------------------------------------------
// 상태 적용 (모든 기기)

void UPDOctoPhaseComponent::SetState(const EPDOctoPhase Phase, const bool bGrowCapsule)
{
	const EPDOctoPhase Previous = State.Phase;
	State.Phase = Phase;
	State.bGrowCapsule = bGrowCapsule;
	if (Phase == EPDOctoPhase::Transforming) State.TransformStartServerTime = GetServerTime();
	ApplyState(Previous);
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
}

void UPDOctoPhaseComponent::OnRep_State(const FPDOctoPhaseState& PreviousState)
{
	ApplyState(PreviousState.Phase);
}

void UPDOctoPhaseComponent::ApplyState(const EPDOctoPhase PreviousPhase)
{
	APDOcto* Octo = GetOcto();
	if (!Octo) return;
	const UPDOctoConfigData& Base = GetBaseConfig();
	UCharacterMovementComponent* Movement = Octo->GetCharacterMovement();
	switch (State.Phase)
	{
	case EPDOctoPhase::Phase1:
		SetComponentTickEnabled(false);
		Phase2Config = nullptr;
		ApplyGrowth(0.0f);
		ApplyColor(0.0f);
		if (UFXSystemComponent* FX = AuraFX.Get()) FX->Deactivate();
		AuraFX.Reset();
		if (Movement && bBaseCaptured) Movement->MaxWalkSpeed = BaseMaxWalkSpeed;
		ApplySearchSpeed(1.0f);
		return;
	case EPDOctoPhase::Transforming:
		// 늦게 들어온 참가자도 지금 비율부터 커진다.
		SetComponentTickEnabled(true);
		ApplyGrowth(GetTransformAlpha());
		ApplyColor(GetTransformAlpha());
		return;
	case EPDOctoPhase::Phase2:
		SetComponentTickEnabled(false);
		// 2페이즈 동안 옥토의 모든 판정·동작·시야가 이 설정을 읽는다.
		if (!Phase2Config) Phase2Config = UPDOctoConfigData::MakePhase2Config(Base, this);
		ApplyGrowth(1.0f);
		ApplyColor(1.0f);
		// 변신이 끝나는 순간 발밑 FX(변신을 지켜본 참가자만, 늦게 들어와 바로 2페이즈를 받은 참가자는 띄우지 않는다).
		if (PreviousPhase == EPDOctoPhase::Transforming && GetNetMode() != NM_DedicatedServer)
		{
			const FVector Feet = Octo->GetActorLocation() - FVector(0.0f, 0.0f, Octo->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			PDOctoFX::SpawnAtLocation(this, Base.TransformEndFX.System, Feet,
				FRotator(0.0f, Octo->GetActorRotation().Yaw, 0.0f), Base.TransformEndFX.Scale);
		}
		if (!AuraFX.IsValid() && GetNetMode() != NM_DedicatedServer)
		{
			AuraFX = PDOctoFX::SpawnAttached(Base.Phase2AuraFX.System, Octo->GetMesh(),
				Octo->GetMesh()->DoesSocketExist(Base.Phase2AuraSocket) ? Base.Phase2AuraSocket : NAME_None, Base.Phase2AuraFX.Scale);
		}
		if (Movement && bBaseCaptured) Movement->MaxWalkSpeed = BaseMaxWalkSpeed * Base.Phase2MoveSpeedScale;
		ApplySearchSpeed(Base.Phase2MoveSpeedScale);
		return;
	default:
		return;
	}
}

void UPDOctoPhaseComponent::ApplyGrowth(const float Alpha)
{
	APDOcto* Octo = GetOcto();
	if (!Octo || !bBaseCaptured) return;
	USkeletalMeshComponent* Mesh = Octo->GetMesh();
	UCapsuleComponent* Capsule = Octo->GetCapsuleComponent();
	if (!Mesh || !Capsule) return;
	const float Smooth = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(Alpha, 0.0f, 1.0f));
	const float Scale = FMath::Lerp(1.0f, GetBaseConfig().Phase2GrowthScale, Smooth);
	const float CapsuleScale = State.bGrowCapsule ? Scale : 1.0f;
	// 서버는 변신 중에만 옮길 자리 쪽으로 수평 이동한다. 변신 밖(끝·귀환 초기화)에서는 수평 위치를 바꾸지 않는다.
	const bool bTransforming = State.Phase == EPDOctoPhase::Transforming;
	const FVector Shift = bTransforming ? TransformShift * Smooth : AppliedShift;
	if (FMath::IsNearlyEqual(Scale, AppliedScale) && FMath::IsNearlyEqual(CapsuleScale, AppliedCapsuleScale) && Shift.Equals(AppliedShift)) return;

	const float OldHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
	Capsule->SetCapsuleSize(BaseCapsuleRadius * CapsuleScale, BaseCapsuleHalfHeight * CapsuleScale);
	// 메시 원점은 발밑이다. 캡슐과 같은 비율로 내려 발이 캡슐 바닥에 붙어 있게 한다.
	const FVector MeshLocation = BaseMeshLocation * CapsuleScale;
	Mesh->SetRelativeLocation(MeshLocation);
	Mesh->SetRelativeScale3D(BaseMeshScale * Scale);
	// 참가자 위치 보정(부드럽게 따라가기)의 기준 메시 위치도 맞춘다.
	Octo->CacheInitialMeshOffset(MeshLocation, Mesh->GetRelativeRotation());
	if (Octo->HasAuthority())
	{
		// 발 높이를 지킨다: 캡슐이 커진 만큼 위로, 옮길 자리 쪽으로. 위치는 이동 복제로 참가자에게 간다.
		const FVector Delta = (Shift - AppliedShift) + FVector(0.0f, 0.0f, Capsule->GetUnscaledCapsuleHalfHeight() - OldHalfHeight);
		if (!Delta.IsNearlyZero()) Octo->SetActorLocation(Octo->GetActorLocation() + Delta, false, nullptr, ETeleportType::TeleportPhysics);
	}
	AppliedScale = Scale;
	AppliedCapsuleScale = CapsuleScale;
	// 변신이 끝나면 다음 변신의 기준을 비운다.
	AppliedShift = bTransforming ? Shift : FVector::ZeroVector;
}

void UPDOctoPhaseComponent::ApplySearchSpeed(const float Scale)
{
	const APDOcto* Octo = GetOcto();
	const APDOctoAIController* Controller = Octo ? Cast<APDOctoAIController>(Octo->GetController()) : nullptr;
	UPDAISearchSweepComponent* Sweep = Controller ? Controller->GetSearchSweep() : nullptr;
	if (!Sweep) return;
	// 수색 이동 속도도 보폭에 맞춰 키운다(수색 중 바뀌면 다음 수색부터 적용된다).
	if (!BaseSearchSpeed.IsSet()) BaseSearchSpeed = Sweep->Speed;
	Sweep->Speed = BaseSearchSpeed.GetValue() * Scale;
}

void UPDOctoPhaseComponent::ApplyColor(const float Alpha)
{
	const APDOcto* Octo = GetOcto();
	const UPDOctoConfigData& Base = GetBaseConfig();
	if (!Octo || !Octo->GetMesh() || GetNetMode() == NM_DedicatedServer) return;
	const float Weight = FMath::Clamp(Alpha, 0.0f, 1.0f);
	// 머티리얼 파라미터를 처음 바꿀 때 메시가 동적 머티리얼 인스턴스를 만든다(원본 에셋은 바뀌지 않는다).
	if (!Base.Phase2ScalarParameter.IsNone())
	{
		Octo->GetMesh()->SetScalarParameterValueOnMaterials(Base.Phase2ScalarParameter, Base.Phase2ScalarValue * Weight);
	}
	if (!Base.Phase2ColorParameter.IsNone())
	{
		Octo->GetMesh()->SetVectorParameterValueOnMaterials(Base.Phase2ColorParameter,
			FVector(Base.Phase2Color.R, Base.Phase2Color.G, Base.Phase2Color.B) * Weight);
	}
}

void UPDOctoPhaseComponent::TickComponent(const float DeltaTime, const ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (State.Phase != EPDOctoPhase::Transforming)
	{
		SetComponentTickEnabled(false);
		return;
	}
	const float Alpha = GetTransformAlpha();
	ApplyGrowth(Alpha);
	ApplyColor(Alpha);
}

// ---------------------------------------------------------------------------
// 수명

void UPDOctoPhaseComponent::BeginPlay()
{
	Super::BeginPlay();
	APDOcto* Octo = GetOcto();
	if (!Octo) return;
	// BP에서 정한 1페이즈 크기(액터 스케일 1 기준). 2페이즈는 이 값에 성장 배율을 곱한다.
	if (const UCapsuleComponent* Capsule = Octo->GetCapsuleComponent())
	{
		BaseCapsuleRadius = Capsule->GetUnscaledCapsuleRadius();
		BaseCapsuleHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
	}
	if (const USkeletalMeshComponent* Mesh = Octo->GetMesh())
	{
		BaseMeshLocation = Mesh->GetRelativeLocation();
		BaseMeshScale = Mesh->GetRelativeScale3D();
	}
	if (const UCharacterMovementComponent* Movement = Octo->GetCharacterMovement()) BaseMaxWalkSpeed = Movement->MaxWalkSpeed;
	bBaseCaptured = true;
	// 먼저 받은 복제 상태(늦게 들어온 참가자)를 반영한다.
	if (State.Phase != EPDOctoPhase::Phase1) ApplyState(EPDOctoPhase::Phase1);
	if (!Octo->HasAuthority()) return;
	if (const UPDAbilitySystemComponent* ASC = Octo->GetPDAbilitySystemComponent())
	{
		if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>())
		{
			DamagedHandle = HealthSet->OnDamaged.AddUObject(this, &ThisClass::HandleDamaged);
		}
	}
}

void UPDOctoPhaseComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner() && GetOwner()->HasAuthority()) SetImmune(false);
	if (const APDOcto* Octo = GetOcto(); Octo && DamagedHandle.IsValid())
	{
		if (const UPDAbilitySystemComponent* ASC = Octo->GetPDAbilitySystemComponent())
		{
			if (const UPDHealthAttributeSet* HealthSet = ASC->GetSet<UPDHealthAttributeSet>()) HealthSet->OnDamaged.Remove(DamagedHandle);
		}
	}
	DamagedHandle.Reset();
	if (UFXSystemComponent* FX = AuraFX.Get()) FX->Deactivate();
	AuraFX.Reset();
	Super::EndPlay(EndPlayReason);
}

void UPDOctoPhaseComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, State);
}
