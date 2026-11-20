#include "PDCameraFreelookComponent.h"
#include "PDPointFireTestComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"

bool UPDCameraFreelookRotationModifier::ProcessViewRotation(AActor* ViewTarget, float DeltaTime,
	FRotator& ViewRotation, FRotator& DeltaRotation)
{
	if (UPDCameraFreelookComponent* Component = Freelook.Get())
	{
		Component->ProcessViewRotation(ViewTarget, DeltaRotation);
	}
	return false;
}

void UPDCameraFreelookComponent::BeginPlay()
{
	Super::BeginPlay();
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		Character->ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::OnControllerChanged);
		SetCameraManager(Character->GetController());
	}
}

void UPDCameraFreelookComponent::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		Character->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::OnControllerChanged);
	}
	SetCameraManager(nullptr);
	Super::EndPlay(EndPlayReason);
}

void UPDCameraFreelookComponent::OnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	SetCameraManager(NewController);
}

void UPDCameraFreelookComponent::SetCameraManager(AController* Controller)
{
	APlayerController* PC = Cast<APlayerController>(Controller);
	APlayerCameraManager* NewManager = PC && PC->IsLocalPlayerController() ? PC->PlayerCameraManager.Get() : nullptr;
	if (NewManager && CameraManager.Get() == NewManager && Modifier.IsValid())
	{
		return;
	}

	EndFreelook();
	RestoreMovementRotation();
	if (APlayerCameraManager* PreviousManager = CameraManager.Get())
	{
		PreviousManager->RemoveCameraModifier(Modifier.Get());
	}
	Modifier.Reset();
	CameraManager = NewManager;
	if (NewManager)
	{
		auto* NewModifier = Cast<UPDCameraFreelookRotationModifier>(NewManager->AddNewCameraModifier(UPDCameraFreelookRotationModifier::StaticClass()));
		if (NewModifier)
		{
			NewModifier->Freelook = this;
			Modifier = NewModifier;
		}
	}
}

void UPDCameraFreelookComponent::ProcessViewRotation(AActor* ViewTarget, FRotator& DeltaRotation)
{
	ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner());
	const APlayerController* PC = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!Character || ViewTarget != Character || !PC || PC->GetPawn() != Character || !Character->IsAlive() || PC->IsLookInputIgnored())
	{
		EndFreelook();
		RestoreMovementRotation();
		return;
	}

	USpringArmComponent& Boom = *Character->CameraBoom;
	const UPDPointFireTestComponent* PointFire = Character->FindComponentByClass<UPDPointFireTestComponent>();
	// The existing shoulder and aim modes use the center of the view for targeting.
	const bool bHoldAlt = Character->GetAimState() == EPDAimState::Idle
		&& (!PointFire || !PointFire->IsPointFireRaised())
		&& (PC->IsInputKeyDown(EKeys::LeftAlt) || PC->IsInputKeyDown(EKeys::RightAlt));
	UTPSCharacterMovementComponent& Movement = *Character->GetTPSMovement();
	// Input can reapply the stock movement policy. The camera manager runs after input and before movement.
	Movement.bOrientRotationToMovement = false;
	Movement.bUseControllerDesiredRotation = !bHoldAlt;
	bOverridingMovementRotation = true;

	if (!bHoldAlt)
	{
		EndFreelook();
		return;
	}

	if (!bFreelooking)
	{
		FreelookRotation = Boom.GetTargetRotation().GetNormalized();
		SavedBoomRotation = Boom.GetRelativeRotation();
		bSavedAbsoluteRotation = Boom.IsUsingAbsoluteRotation();
		bSavedUseControlRotation = Boom.bUsePawnControlRotation;
		Boom.bUsePawnControlRotation = false;
		Boom.SetUsingAbsoluteRotation(true);
		bFreelooking = true;
	}

	// This delta already includes the controller's sensitivity and inversion settings.
	FreelookRotation.Pitch += DeltaRotation.Pitch;
	FreelookRotation.Yaw = FRotator::NormalizeAxis(FreelookRotation.Yaw + DeltaRotation.Yaw);
	if (APlayerCameraManager* Manager = CameraManager.Get())
	{
		Manager->LimitViewPitch(FreelookRotation, Manager->ViewPitchMin, Manager->ViewPitchMax);
	}
	Boom.SetWorldRotation(FreelookRotation);
	DeltaRotation = FRotator::ZeroRotator;
}

void UPDCameraFreelookComponent::EndFreelook()
{
	if (!bFreelooking)
	{
		return;
	}
	bFreelooking = false;
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		USpringArmComponent& Boom = *Character->CameraBoom;
		Boom.SetUsingAbsoluteRotation(bSavedAbsoluteRotation);
		Boom.SetRelativeRotation(SavedBoomRotation);
		Boom.bUsePawnControlRotation = bSavedUseControlRotation;
	}
}

void UPDCameraFreelookComponent::RestoreMovementRotation()
{
	if (!bOverridingMovementRotation)
	{
		return;
	}
	bOverridingMovementRotation = false;
	if (ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(GetOwner()))
	{
		UTPSCharacterMovementComponent& Movement = *Character->GetTPSMovement();
		Movement.bOrientRotationToMovement = !Movement.IsAimingRequested();
		Movement.bUseControllerDesiredRotation = Movement.IsAimingRequested();
	}
}
