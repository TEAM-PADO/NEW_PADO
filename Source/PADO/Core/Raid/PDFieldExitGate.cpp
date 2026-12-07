#include "Core/Raid/PDFieldExitGate.h"

#include "Character/PDCharacterBase.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Interaction/Component/PDInteractionComponent.h"
#include "Net/UnrealNetwork.h"

namespace
{
	constexpr float LastLockTime = 2.93f;
	constexpr float ChargeCompleteTime = 4.3f;
	constexpr float SurfaceStartTime = 4.45f;
	constexpr float AnimationTimelineDuration = 5.f;
	constexpr float ClosingRate = 1.45f;
	constexpr float LockTravel = 12.5f;
	constexpr float RotorDegrees = 26.f;

	float Ease(const float Seconds, const float Start, const float End)
	{
		return FMath::SmoothStep(Start, End, Seconds);
	}
}

APDFieldExitGate::APDFieldExitGate()
{
	bReplicates = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	ExtractionDuration = .01f;
	GateRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GateRoot"));
	GateRoot->SetMobility(EComponentMobility::Static);
	SetRootComponent(GateRoot);
	ExtractionBox->SetupAttachment(GateRoot);
	ExtractionBox->SetRelativeLocation(FVector(0, 0, 206));
	ExtractionBox->SetBoxExtent(FVector(205, 180, 206));

	const auto Mesh = [this](const TCHAR* Name, const bool bMoves, const bool bCollision)
	{
		auto* Component = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Component->SetupAttachment(GateRoot);
		Component->SetMobility(bMoves ? EComponentMobility::Movable : EComponentMobility::Static);
		Component->SetCollisionProfileName(bCollision ? TEXT("BlockAll") : TEXT("NoCollision"));
		Component->SetGenerateOverlapEvents(false);
		return Component;
	};
	Housing = Mesh(TEXT("Housing"), false, true);
	Rotor = Mesh(TEXT("Rotor"), true, false);
	LockA = Mesh(TEXT("LockA"), true, false);
	LockB = Mesh(TEXT("LockB"), true, false);
	LockC = Mesh(TEXT("LockC"), true, false);
	ConsoleHousing = Mesh(TEXT("ConsoleHousing"), false, true);
	PushCap = Mesh(TEXT("PushCap"), true, false);
	PowerSupply = Mesh(TEXT("PowerSupply"), false, true);
	Emitters = Mesh(TEXT("Emitters"), false, false);
	TransferSurface = Mesh(TEXT("TransferSurface"), false, true);
	TransferSurface->SetCastShadow(false);
}

void APDFieldExitGate::BeginPlay()
{
	Super::BeginPlay();
	RotorRest = Rotor->GetRelativeRotation().Quaternion();
	ButtonRest = PushCap->GetRelativeLocation();
	LockRest[0] = LockA->GetRelativeLocation();
	LockRest[1] = LockB->GetRelativeLocation();
	LockRest[2] = LockC->GetRelativeLocation();
	// Apply the solid backing to instances saved with the old visual-only membrane.
	TransferSurface->SetCollisionProfileName(TEXT("BlockAll"));
	TransferSurface->SetHiddenInGame(false);
	OnRep_ActivationTime();
}

void APDFieldExitGate::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDFieldExitGate, ActivationTime);
}

bool APDFieldExitGate::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	return ActivationTime < 0.0 && !ExitId.IsNone() && CanUseConsole(Context);
}

bool APDFieldExitGate::CanUseConsole(const FPDInteractionContextStruct& Context) const
{
	const APDCharacterBase* Pawn = Context.Instigator.Get();
	const UPDInteractionComponent* Interaction = Pawn ? Pawn->GetInteractionComponent() : nullptr;
	return Interaction && Pawn->IsPlayerControlled() && Pawn->GetWorld() == GetWorld()
		&& (!Context.AimedComponent || Context.AimedComponent == ConsoleHousing)
		&& ConsoleHousing->GetStaticMesh()
		&& Interaction->CanReachTargetComponent(ConsoleHousing, PushCap->GetComponentLocation());
}

FVector APDFieldExitGate::GetConsolePromptLocation() const
{
	const FBoxSphereBounds& Bounds = ConsoleHousing->Bounds;
	return Bounds.Origin + FVector(0.0, 0.0, Bounds.BoxExtent.Z + 18.0);
}

bool APDFieldExitGate::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	if (!HasAuthority() || !CanInteract_Implementation(Context))
	{
		return false;
	}
	ActivationTime = GetServerTime();
	PreviousPositions.Reset();
	OnRep_ActivationTime();
	ForceNetUpdate();
	return true;
}

bool APDFieldExitGate::IsGateOpen() const
{
	const double Age = GetServerTime() - ActivationTime;
	const double Duration = GetActivationDuration();
	return ActivationTime >= 0.0 && Age >= Duration && Age < Duration + OpenDuration;
}

FPDFieldExitStatus APDFieldExitGate::GetStatus() const
{
	FPDFieldExitStatus Status;
	if (ActivationTime < 0.0)
	{
		return Status;
	}
	const double Age = FMath::Max(0.0, GetServerTime() - ActivationTime);
	const double Duration = GetActivationDuration();
	if (Age < Duration)
	{
		Status.Phase = EPDFieldExitPhase::Charging;
		Status.Remaining = static_cast<float>(Duration - Age);
		Status.Duration = static_cast<float>(Duration);
	}
	else if (Age < Duration + OpenDuration)
	{
		Status.Phase = EPDFieldExitPhase::Open;
		Status.Remaining = static_cast<float>(Duration + OpenDuration - Age);
		Status.Duration = OpenDuration;
	}
	else
	{
		Status.Phase = EPDFieldExitPhase::Closing;
	}
	return Status;
}

float APDFieldExitGate::GetActivationDuration() const
{
	return FMath::Max(.1f, ActivationDuration);
}

void APDFieldExitGate::OnRep_ActivationTime()
{
	SetActorTickEnabled(ActivationTime >= 0.0);
	if (ActivationTime < 0.0 && GetNetMode() != NM_DedicatedServer && HasActorBegunPlay())
	{
		UpdateMechanism(0.f, false);
	}
}

void APDFieldExitGate::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (ActivationTime < 0.0)
	{
		return;
	}
	const double Age = FMath::Max(0.0, GetServerTime() - ActivationTime);
	const double Duration = GetActivationDuration();
	const double ClosingAge = Age - (Duration + OpenDuration);
	const bool bClosing = ClosingAge >= 0.0;
	// Fit the authored charging sequence into the configured time. Rewind the
	// visual sequence at its fixed closing rate after the open window.
	const float PoseTime = bClosing
		? FMath::Max(0.f, AnimationTimelineDuration - static_cast<float>(ClosingAge) * ClosingRate)
		: AnimationTimelineDuration * static_cast<float>(FMath::Min(1.0, Age / Duration));
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateMechanism(PoseTime, bClosing);
	}
	if (!HasAuthority())
	{
		return;
	}
	if (Age >= Duration && !bClosing)
	{
		DetectTraversals();
	}
	else
	{
		PreviousPositions.Reset();
	}
	if (bClosing && PoseTime <= 0.f)
	{
		ActivationTime = -1.0;
		OnRep_ActivationTime();
		ForceNetUpdate();
	}
}

void APDFieldExitGate::ApplyPreviewPose(const float Seconds, const float LampCharge)
{
	// 실제 가동 중에는 서버 시간 기준 연출이 우선한다.
	if (ActivationTime >= 0.0 || !HasActorBegunPlay())
	{
		return;
	}
	UpdateMechanism(FMath::Clamp(Seconds, 0.f, ChargeCompleteTime), false);
	Emitters->SetCustomPrimitiveDataFloat(0, FMath::Clamp(LampCharge, 0.f, 1.f));
}

float APDFieldExitGate::GetPreviewPoseEndTime()
{
	return ChargeCompleteTime;
}

void APDFieldExitGate::UpdateMechanism(const float Seconds, const bool bClosing)
{
	const float Press = bClosing ? 0.f : Ease(Seconds, 0.f, .13f) * (1.f - Ease(Seconds, .24f, .40f));
	PushCap->SetRelativeLocation(ButtonRest + ButtonTravel * Press);
	const float Turn = Ease(Seconds, .51f, 2.03f);
	Rotor->SetRelativeRotation(RotorRest * FQuat(FVector::YAxisVector, FMath::DegreesToRadians(RotorDegrees * Turn)));
	const FVector Axis = Rotor->GetRelativeLocation();
	UStaticMeshComponent* Locks[] = {LockA, LockB, LockC};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Locks); ++Index)
	{
		const float Impressed = Ease(Seconds, 2.10f + Index * .13f, LastLockTime - (2 - Index) * .13f);
		const FVector Radial = LockRest[Index] - Axis;
		const FVector Inward = -FVector(Radial.X, 0, Radial.Z).GetSafeNormal();
		Locks[Index]->SetRelativeLocation(LockRest[Index] + Inward * LockTravel * Impressed);
	}

	const float Opening = Ease(Seconds, SurfaceStartTime, AnimationTimelineDuration);
	const float ConsoleState = Seconds >= AnimationTimelineDuration && !bClosing ? 2.f : (Seconds >= .13f ? 1.f : 0.f);
	ConsoleHousing->SetCustomPrimitiveDataFloat(0, ConsoleState);
	Emitters->SetCustomPrimitiveDataFloat(0, Ease(Seconds, .42f, ChargeCompleteTime));
	TransferSurface->SetCustomPrimitiveDataFloat(0, Opening);
}

void APDFieldExitGate::DetectTraversals()
{
	TArray<UPrimitiveComponent*> Overlaps;
	ExtractionBox->GetOverlappingComponents(Overlaps);
	TMap<TWeakObjectPtr<APawn>, FVector> CurrentPositions;
	CurrentPositions.Reserve(Overlaps.Num());
	const FTransform Plane = ExtractionBox->GetComponentTransform();
	for (UPrimitiveComponent* Component : Overlaps)
	{
		APawn* Pawn = IsValid(Component) ? Cast<APawn>(Component->GetOwner()) : nullptr;
		if (!Pawn || Component != Pawn->GetRootComponent() || !Pawn->IsPlayerControlled())
		{
			continue;
		}
		const FVector Current = Plane.InverseTransformPosition(Pawn->GetActorLocation());
		const FVector* Before = PreviousPositions.Find(Pawn);
		CurrentPositions.Add(Pawn, Current);
		if (!Before || Before->Y <= 0.0 || Current.Y > 0.0)
		{
			continue;
		}
		// The positive Y side is the console side. The extraction plane is inside the
		// recess, in front of the solid backing. Test the crossing point within the aperture.
		const double AtPlane = Before->Y / (Before->Y - Current.Y);
		const FVector Contact = FMath::Lerp(*Before, Current, AtPlane);
		if (FMath::Square(Contact.X) + FMath::Square(Contact.Z) < FMath::Square(ApertureRadius))
		{
			TrackPlayer(Pawn);
			if (IsActorBeingDestroyed())
			{
				return;
			}
		}
	}
	PreviousPositions = MoveTemp(CurrentPositions);
}
