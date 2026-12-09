#include "TPSCharacterMovementComponent.h"

#include "GameFramework/Character.h"
#include "PADO/Character/PDCharacterBase.h"
#include "Net/UnrealNetwork.h"

class FSavedMove_TPSCharacter final : public FSavedMove_Character
{
public:
	virtual void Clear() override
	{
		Super::Clear();
		SavedMovementIntent = 0;
	}

	virtual uint8 GetCompressedFlags() const override
	{
		return Super::GetCompressedFlags() | SavedMovementIntent;
	}

	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
	{
		if (!NewMove.IsValid()
			|| SavedMovementIntent != (NewMove->GetCompressedFlags() & UTPSCharacterMovementComponent::IntentMask))
		{
			return false;
		}
		return Super::CanCombineWith(NewMove, Character, MaxDelta);
	}

	virtual void SetMoveFor(ACharacter* Character, float MoveDeltaTime, const FVector& NewAcceleration,
		FNetworkPredictionData_Client_Character& ClientData) override
	{
		Super::SetMoveFor(Character, MoveDeltaTime, NewAcceleration, ClientData);
		const UTPSCharacterMovementComponent* Movement = CastChecked<UTPSCharacterMovementComponent>(Character->GetCharacterMovement());
		SavedMovementIntent = Movement->GetMovementIntent();
	}

	virtual void PrepMoveFor(ACharacter* Character) override
	{
		Super::PrepMoveFor(Character);
		UTPSCharacterMovementComponent* Movement = CastChecked<UTPSCharacterMovementComponent>(Character->GetCharacterMovement());
		Movement->ApplyMovementIntent(SavedMovementIntent);
	}

private:
	using Super = FSavedMove_Character;
	uint8 SavedMovementIntent = 0;
};

class FNetworkPredictionData_Client_TPSCharacter final : public FNetworkPredictionData_Client_Character
{
public:
	explicit FNetworkPredictionData_Client_TPSCharacter(const UCharacterMovementComponent& Movement)
		: FNetworkPredictionData_Client_Character(Movement)
	{
	}

	virtual FSavedMovePtr AllocateNewMove() override
	{
		return FSavedMovePtr(new FSavedMove_TPSCharacter());
	}
};

UTPSCharacterMovementComponent::UTPSCharacterMovementComponent()
{
	SetIsReplicatedByDefault(true);
	GetNavAgentPropertiesRef().bCanCrouch = true;
	MaxWalkSpeed = RunningSpeed;
	MaxWalkSpeedCrouched = 150.f;
	// 엔진 기본값은 앉은 채로 턱·모서리 아래로 내려가지 못한다. 앉은 상태로 단상이나 계단참에 갇히지 않게 허용한다.
	bCanWalkOffLedgesWhenCrouching = true;
	RotationRate = FRotator(0.f, 540.f, 0.f);
	ApplyRotationPolicy();
}

void UTPSCharacterMovementComponent::BeginPlay()
{
	Super::BeginPlay();
	ApplyRotationPolicy();
	PublishMovementIntent();
}

void UTPSCharacterMovementComponent::SetWantsToWalk(bool bNewWantsToWalk)
{
	const uint8 NewIntent = bNewWantsToWalk
		? GetMovementIntent() | FSavedMove_Character::FLAG_Custom_0
		: GetMovementIntent() & ~FSavedMove_Character::FLAG_Custom_0;
	ApplyMovementIntent(NewIntent);
}

void UTPSCharacterMovementComponent::SetWantsToSprint(bool bNewWantsToSprint)
{
	const uint8 NewIntent = bNewWantsToSprint
		? GetMovementIntent() | FSavedMove_Character::FLAG_Custom_1
		: GetMovementIntent() & ~FSavedMove_Character::FLAG_Custom_1;
	ApplyMovementIntent(NewIntent);
}

void UTPSCharacterMovementComponent::SetWantsToAim(bool bNewWantsToAim)
{
	const uint8 NewIntent = bNewWantsToAim
		? GetMovementIntent() | FSavedMove_Character::FLAG_Custom_2
		: GetMovementIntent() & ~FSavedMove_Character::FLAG_Custom_2;
	ApplyMovementIntent(NewIntent);
}

bool UTPSCharacterMovementComponent::IsSprinting() const
{
	return bWantsToSprint && !bWantsToWalk && !bWantsToAim && !IsCrouching();
}

float UTPSCharacterMovementComponent::GetMaxSpeed() const
{
    if (const APDCharacterBase* Body = Cast<APDCharacterBase>(CharacterOwner); Body && !Body->IsAlive()) return 0.0f;
	if (MovementMode != MOVE_Walking && MovementMode != MOVE_NavWalking && MovementMode != MOVE_Falling)
	{
		return Super::GetMaxSpeed();
	}

	return GetScaledIntentSpeed();
}

float UTPSCharacterMovementComponent::GetScaledIntentSpeed() const
{
	const float AimScale = bWantsToAim ? 1.f : UnaimedSpeedScale;
	return FMath::Max(0.f, GetIntentSpeed() * ExternalSpeedScale * AimScale);
}

ETPSGait UTPSCharacterMovementComponent::GetLocomotionGait() const
{
	if (IsCrouching() || bWantsToAim || bWantsToWalk)
	{
		return ETPSGait::Walk;
	}
	// 기본 속도 두 개의 중간값을 경계로 삼아, 느려진 속도에 가장 가까운 걸음 상태를 고른다.
	const float Speed = GetScaledIntentSpeed();
	if (IsSprinting() && Speed >= (RunningSpeed + SprintingSpeed) * 0.5f)
	{
		return ETPSGait::Sprint;
	}
	return Speed >= (WalkingSpeed + RunningSpeed) * 0.5f ? ETPSGait::Run : ETPSGait::Walk;
}

float UTPSCharacterMovementComponent::GetIntentSpeed() const
{
	// Keep the engine's native crouch speed and its airborne behavior.
	if (IsMovingOnGround() && IsCrouching())
	{
		return MaxWalkSpeedCrouched;
	}
	if (bWantsToAim)
	{
		return bWantsToWalk ? FMath::Min(WalkingSpeed, AimingSpeed) : AimingSpeed;
	}
	if (bWantsToWalk)
	{
		return WalkingSpeed;
	}
	return IsSprinting() ? SprintingSpeed : RunningSpeed;
}

void UTPSCharacterMovementComponent::SetExternalSpeedScale(float NewScale)
{
	ExternalSpeedScale = FMath::IsFinite(NewScale) ? FMath::Max(0.f, NewScale) : 1.f;
}

void UTPSCharacterMovementComponent::SetUnaimedSpeedScale(float NewScale)
{
	UnaimedSpeedScale = FMath::IsFinite(NewScale) ? FMath::Max(0.f, NewScale) : 1.f;
}

FNetworkPredictionData_Client* UTPSCharacterMovementComponent::GetPredictionData_Client() const
{
	if (!ClientPredictionData)
	{
		UTPSCharacterMovementComponent* MutableThis = const_cast<UTPSCharacterMovementComponent*>(this);
		MutableThis->ClientPredictionData = new FNetworkPredictionData_Client_TPSCharacter(*this);
	}
	return ClientPredictionData;
}

void UTPSCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);
	// 빈사 진입 전에 전송된 이동도 점프를 다시 켜지 못한다.
	if (APDCharacterBase* Body = Cast<APDCharacterBase>(CharacterOwner); Body && !Body->IsAlive())
	{
		Body->StopJumping();
		bWantsToCrouch = false;
	}
	ApplyMovementIntent(Flags);
}

bool UTPSCharacterMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
	// A correction replays historical intent. Preserve input received since the last saved move.
	const uint8 CurrentIntent = GetMovementIntent();
	const bool bReplayedMoves = Super::ClientUpdatePositionAfterServerUpdate();
	ApplyMovementIntent(CurrentIntent);
	return bReplayedMoves;
}

void UTPSCharacterMovementComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UTPSCharacterMovementComponent, ReplicatedMovementIntent, COND_SimulatedOnly);
}

uint8 UTPSCharacterMovementComponent::GetMovementIntent() const
{
	return (bWantsToWalk ? FSavedMove_Character::FLAG_Custom_0 : 0)
		| (bWantsToSprint ? FSavedMove_Character::FLAG_Custom_1 : 0)
		| (bWantsToAim ? FSavedMove_Character::FLAG_Custom_2 : 0);
}

void UTPSCharacterMovementComponent::ApplyMovementIntent(uint8 NewIntent)
{
    if (const APDCharacterBase* Body = Cast<APDCharacterBase>(CharacterOwner); Body && !Body->IsAlive()) NewIntent = 0;
	bWantsToWalk = (NewIntent & FSavedMove_Character::FLAG_Custom_0) != 0;
	bWantsToSprint = (NewIntent & FSavedMove_Character::FLAG_Custom_1) != 0;
	bWantsToAim = (NewIntent & FSavedMove_Character::FLAG_Custom_2) != 0;
	ApplyRotationPolicy();
	PublishMovementIntent();
}

void UTPSCharacterMovementComponent::ApplyRotationPolicy()
{
	if (bWantsToAim && !bUsingAimRotationRate)
	{
		NonAimingRotationRateYaw = RotationRate.Yaw;
	}
	if (bWantsToAim)
	{
		RotationRate.Yaw = AimingRotationRate;
	}
	else if (bUsingAimRotationRate)
	{
		RotationRate.Yaw = NonAimingRotationRateYaw;
	}
	bUsingAimRotationRate = bWantsToAim;
	bOrientRotationToMovement = !bWantsToAim;
	bUseControllerDesiredRotation = bWantsToAim;
}

void UTPSCharacterMovementComponent::PublishMovementIntent()
{
	if (CharacterOwner && CharacterOwner->HasAuthority())
	{
		const uint8 NewIntent = GetMovementIntent();
		if (ReplicatedMovementIntent != NewIntent)
		{
			ReplicatedMovementIntent = NewIntent;
			CharacterOwner->ForceNetUpdate();
		}
	}
}

void UTPSCharacterMovementComponent::OnRep_MovementIntent()
{
	ApplyMovementIntent(ReplicatedMovementIntent & IntentMask);
}
