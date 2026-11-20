#include "PDPointFireTestComponent.h"

#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "Engine/World.h"
#include "InputAction.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/Character/PDPlayerController.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/Definition/PDItemDefinition.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"

UPDPointFireTestComponent::UPDPointFireTestComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UPDPointFireTestComponent::BeginPlay()
{
	Super::BeginPlay();
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		Character->ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::OnControllerChanged);
		Character->GetTPSMovement()->AddTickPrerequisiteComponent(this);
		BindController(Cast<APDPlayerController>(Character->GetController()));
	}
}

void UPDPointFireTestComponent::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	BindController(nullptr);
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		Character->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::OnControllerChanged);
		Character->GetTPSMovement()->RemoveTickPrerequisiteComponent(this);
	}
	Super::EndPlay(EndPlayReason);
}

void UPDPointFireTestComponent::OnControllerChanged(APawn*, AController*, AController* NewController)
{
	BindController(Cast<APDPlayerController>(NewController));
}

void UPDPointFireTestComponent::BindController(APDPlayerController* NewController)
{
	if (Controller.Get() == NewController && (LocalInput || !NewController))
	{
		return;
	}

	EndPointFire();
	bTriggerHeld = false;
	if (APDPlayerController* PreviousController = Controller.Get())
	{
		RemoveTickPrerequisiteActor(PreviousController);
		if (LocalInput)
		{
			PreviousController->PopInputComponent(LocalInput);
		}
	}
	if (LocalInput)
	{
		LocalInput->DestroyComponent();
		LocalInput = nullptr;
	}
	Controller.Reset();
	if (!NewController || !NewController->IsLocalPlayerController() || !AttackAction)
	{
		return;
	}

	Controller = NewController;
	AddTickPrerequisiteActor(NewController);
	LocalInput = NewObject<UEnhancedInputComponent>(GetOwner());
	LocalInput->Priority = 10;
	LocalInput->RegisterComponent();
	// Consume just the configured attack action for this controller while it possesses the test pawn.
	LocalInput->BindAction(AttackAction, ETriggerEvent::Started, this, &ThisClass::PressAttack).SetShouldConsume(true);
	LocalInput->BindAction(AttackAction, ETriggerEvent::Completed, this, &ThisClass::ReleaseAttack).SetShouldConsume(true);
	LocalInput->BindAction(AttackAction, ETriggerEvent::Canceled, this, &ThisClass::CancelAttack).SetShouldConsume(true);
	NewController->PushInputComponent(LocalInput);
}

void UPDPointFireTestComponent::PressAttack()
{
	ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner());
	APDPlayerController* PC = Controller.Get();
	if (!Character || !PC || PC->GetPawn() != Character || !Character->IsAlive())
	{
		return;
	}
	PC->OnAttackRequested.Broadcast();
	UPDHeldItemComponent* HeldItems = Character->GetHeldItemComponent();
	APDWorldItemActor* Item = HeldItems ? HeldItems->GetHeldItem() : nullptr;
	const UPDItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	if (!Definition || !Cast<UPDFireActionDefinition>(Definition->UseAction))
	{
		Character->StartAttacking();
		return;
	}
	UTPSCharacterMovementComponent& Movement = *Character->GetTPSMovement();
	if (Movement.IsSprinting() || (Movement.IsSprintingRequested() && !IsManualWalkRequested() && !Character->bIsCrouched))
	{
		return;
	}
	if (Character->GetAimState() != EPDAimState::Idle)
	{
		EndPointFire();
		Character->StartAttacking();
		return;
	}
	if (!Movement.IsMovingOnGround() || Character->bIsCrouched || Character->IsFullBodyActionActive()
		|| Character->IsHeldItemReloading() || HeldItems->AreHandsBlocked() || !HeldItems->IsReadyToUse(Item))
	{
		return;
	}
	if (Phase != EPhase::Inactive && Weapon.Get() != Item)
	{
		EndPointFire();
	}
	if (Phase == EPhase::Inactive)
	{
		bWalkBeforePointFire = Movement.IsWalkingRequested();
		Weapon = Item;
		PhaseTime = 0.0f;
	}
	else if (Phase == EPhase::Lowering)
	{
		PhaseTime = RaiseSeconds;
	}
	bTriggerHeld = true;
	Phase = EPhase::Raising;
	Character->SetWalkIntent(true);
	SetComponentTickEnabled(true);
}

void UPDPointFireTestComponent::ReleaseAttack()
{
	bTriggerHeld = false;
	if (Phase == EPhase::Raising)
	{
		// Keep one accepted tap queued while the weapon comes up.
		return;
	}
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		Character->StopAttacking();
	}
	if (Phase == EPhase::Firing)
	{
		Phase = EPhase::Lowering;
		PhaseTime = 0.0f;
	}
}

void UPDPointFireTestComponent::CancelAttack()
{
	bTriggerHeld = false;
	EndPointFire();
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		Character->StopAttacking();
	}
}

bool UPDPointFireTestComponent::IsManualWalkRequested() const
{
	const APDPlayerController* PC = Controller.Get();
	const UEnhancedPlayerInput* Input = PC ? Cast<UEnhancedPlayerInput>(PC->PlayerInput) : nullptr;
	return Input && WalkAction ? Input->GetActionValue(WalkAction).Get<bool>() : bWalkBeforePointFire;
}

bool UPDPointFireTestComponent::CanKeepPointFire() const
{
	const ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner());
	const APDPlayerController* PC = Controller.Get();
	const UPDHeldItemComponent* HeldItems = Character ? Character->GetHeldItemComponent() : nullptr;
	return Character && PC && PC->GetPawn() == Character && !PC->IsLookInputIgnored()
		&& Character->IsAlive() && Character->GetAimState() == EPDAimState::Idle
		&& !Character->bIsCrouched && !Character->IsFullBodyActionActive() && !Character->IsHeldItemReloading()
		&& HeldItems && Weapon.IsValid() && HeldItems->GetHeldItem() == Weapon.Get()
		&& !HeldItems->AreHandsBlocked() && HeldItems->IsReadyToUse(Weapon.Get())
		&& Character->GetTPSMovement()->IsMovingOnGround()
		&& (!Character->GetTPSMovement()->IsSprintingRequested() || IsManualWalkRequested());
}

bool UPDPointFireTestComponent::IsWithinFiringSpeedAndFacing() const
{
	const ATPSCharacterBase& Character = *CastChecked<ATPSCharacterBase>(GetOwner());
	const UTPSCharacterMovementComponent& Movement = *Character.GetTPSMovement();
	const double YawError = FMath::Abs(FMath::FindDeltaAngleDegrees(Character.GetActorRotation().Yaw, Character.GetControlRotation().Yaw));
	return Movement.IsWalkingRequested() && Character.GetVelocity().Size2D() <= Movement.GetMaxSpeed() + 10.0 && YawError <= 8.0;
}

bool UPDPointFireTestComponent::IsPointFireRaised() const
{
	return Phase != EPhase::Inactive && CanKeepPointFire();
}

bool UPDPointFireTestComponent::CanFireFromPointFire() const
{
	return Phase == EPhase::Firing && CanKeepPointFire() && IsWithinFiringSpeedAndFacing();
}

void UPDPointFireTestComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (Phase == EPhase::Inactive || !CanKeepPointFire())
	{
		EndPointFire();
		return;
	}
	ATPSCharacterBase& Character = *CastChecked<ATPSCharacterBase>(GetOwner());
	UTPSCharacterMovementComponent& Movement = *Character.GetTPSMovement();
	if (!Movement.IsWalkingRequested())
	{
		Character.SetWalkIntent(true);
	}
	Movement.bOrientRotationToMovement = false;
	Movement.bUseControllerDesiredRotation = true;
	PhaseTime += DeltaTime;

	if (Phase == EPhase::Lowering && PhaseTime >= LowerSeconds)
	{
		EndPointFire();
	}
	else if (Phase == EPhase::Raising && PhaseTime >= RaiseSeconds && IsWithinFiringSpeedAndFacing())
	{
		Phase = EPhase::Firing;
		if (!Character.StartAttacking())
		{
			EndPointFire();
		}
		else if (!bTriggerHeld)
		{
			ReleaseAttack();
		}
	}
}

void UPDPointFireTestComponent::EndPointFire()
{
	if (Phase == EPhase::Inactive)
	{
		return;
	}
	const bool bStopFire = Phase == EPhase::Firing;
	Phase = EPhase::Inactive;
	Weapon.Reset();
	SetComponentTickEnabled(false);
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		if (bStopFire)
		{
			Character->StopAttacking();
		}
		// Reapply the character's current walking input and let movement restore its normal rotation policy.
		Character->SetWalkIntent(IsManualWalkRequested());
	}
}
