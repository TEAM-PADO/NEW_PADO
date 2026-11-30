#include "Interaction/Door/PDDoorActor.h"

#include "Character/PDCharacterBase.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"

namespace PDDoor
{
	/**
	 * 상태 변경이 복제로 늦게 도착해도 움직임을 재생하는 여유다. 이보다 오래 지난 변경은
	 * 늦게 접속했거나 관련 범위에 새로 들어온 경우라 소리 없이 바로 맞춘다.
	 */
	constexpr double MaxReplicationDelay = 1.0;
}

APDDoorActor::APDDoorActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetNetUpdateFrequency(10.0f);

	DoorRoot = CreateDefaultSubobject<USceneComponent>(TEXT("DoorRoot"));
	SetRootComponent(DoorRoot);

	FrameMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FrameMesh"));
	FrameMesh->SetupAttachment(DoorRoot);
	FrameMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);

	Hinge = CreateDefaultSubobject<USceneComponent>(TEXT("Hinge"));
	Hinge->SetupAttachment(DoorRoot);

	DoorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DoorMesh"));
	DoorMesh->SetupAttachment(Hinge);
	DoorMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
}

void APDDoorActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	// 복제된 상태가 도착하기 전에 닫힌 자세를 잡아 둔다.
	if (Hinge)
	{
		ClosedHingeRotation = Hinge->GetRelativeRotation().Quaternion();
	}
}

void APDDoorActor::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bMoving)
	{
		MotionElapsed += DeltaSeconds;
		const float Alpha = FMath::Clamp(MotionElapsed / MotionDuration, 0.0f, 1.0f);
		const float Eased = MotionCurve
			? MotionCurve->GetFloatValue(Alpha)
			: FMath::SmoothStep(0.0f, 1.0f, Alpha);
		CurrentYaw = FMath::Lerp(MotionStartYaw, MotionTargetYaw, Eased);
		if (Alpha >= 1.0f)
		{
			FinishMotion();
		}
	}

	if (bRattling)
	{
		RattleElapsed += DeltaSeconds;
		bRattling = RattleElapsed < RattleDuration;
	}

	ApplyPose();
	UpdateTickEnabled();
}

void APDDoorActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(APDDoorActor, DoorState);
	DOREPLIFETIME(APDDoorActor, bLocked);
}

bool APDDoorActor::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	// 잠긴 문도 받아들인다. 열리지 않는다는 것을 덜컹거림으로 보여 준다.
	return Context.Instigator && Context.Instigator->IsAlive();
}

bool APDDoorActor::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	if (!HasAuthority() || !Context.Instigator)
	{
		return false;
	}

	if (IsOpen())
	{
		SetOpenSide(0);
		return true;
	}

	if (!bLocked)
	{
		SetOpenSide(ResolveOpenSide(Context.Instigator));
		return true;
	}

	// 잠긴 문은 완전히 닫힌 뒤에만 덜컹거린다. 덜컹거리는 중의 입력은 무시한다.
	if (bMoving || bRattling)
	{
		return false;
	}
	MulticastRattle(ResolveOpenSide(Context.Instigator));
	return true;
}

void APDDoorActor::SetOpen(const bool bNewOpen, AActor* OpenedBy)
{
	if (!HasAuthority() || bNewOpen == IsOpen())
	{
		return;
	}
	SetOpenSide(bNewOpen ? ResolveOpenSide(OpenedBy) : int8(0));
}

void APDDoorActor::SetLocked(const bool bNewLocked)
{
	if (!HasAuthority() || bLocked == bNewLocked)
	{
		return;
	}
	bLocked = bNewLocked;
	ForceNetUpdate();
}

void APDDoorActor::OnRep_DoorState()
{
	ApplyDoorState();
}

void APDDoorActor::MulticastRattle_Implementation(const int8 Side)
{
	PlayDoorSound(LockedSound);
	RattleSide = Side < 0 ? -1.0f : 1.0f;
	RattleElapsed = 0.0f;
	bRattling = RattleDuration > 0.0f && RattleAngle > 0.0f;
	UpdateTickEnabled();
}

void APDDoorActor::SetOpenSide(const int8 NewOpenSide)
{
	if (DoorState.OpenSide == NewOpenSide)
	{
		return;
	}
	DoorState.OpenSide = NewOpenSide;
	DoorState.ChangedServerTime = GetServerTime();
	ForceNetUpdate();
	ApplyDoorState();
}

void APDDoorActor::ApplyDoorState()
{
	const float TargetYaw = static_cast<float>(DoorState.OpenSide) * FMath::Abs(OpenAngle);
	const float FullDuration = DoorState.OpenSide != 0 ? OpenDuration : CloseDuration;
	const double Now = GetServerTime();
	if (Now < 0.0 || Now - DoorState.ChangedServerTime > FullDuration + PDDoor::MaxReplicationDelay)
	{
		bMoving = false;
		CurrentYaw = TargetYaw;
		ApplyPose();
		UpdateTickEnabled();
		return;
	}
	StartMotion(TargetYaw);
}

int8 APDDoorActor::ResolveOpenSide(const AActor* OpenedBy) const
{
	if (!FMath::IsNearlyZero(CurrentYaw))
	{
		return CurrentYaw > 0.0f ? int8(1) : int8(-1);
	}

	const int8 FixedSide = OpenAngle < 0.0f ? int8(-1) : int8(1);
	if (OpenDirection != EPDDoorOpenDirection::AwayFromOpener || !OpenedBy || !Hinge || !DoorMesh)
	{
		return FixedSide;
	}

	// 경첩 Z축으로 + 회전하면 문짝 중심은 축과 (경첩 → 문짝 중심)의 외적 방향으로 움직인다.
	const FVector LeafCenter = DoorMesh->Bounds.Origin;
	const FVector PositiveMotion = FVector::CrossProduct(
		Hinge->GetUpVector(),
		LeafCenter - Hinge->GetComponentLocation());
	const double TowardOpener = FVector::DotProduct(PositiveMotion, OpenedBy->GetActorLocation() - LeafCenter);
	if (FMath::IsNearlyZero(TowardOpener))
	{
		return FixedSide;
	}
	return TowardOpener > 0.0 ? int8(-1) : int8(1);
}

void APDDoorActor::StartMotion(const float TargetYaw)
{
	if (bMoving && FMath::IsNearlyEqual(MotionTargetYaw, TargetYaw))
	{
		return;
	}
	if (!bMoving && FMath::IsNearlyEqual(CurrentYaw, TargetYaw))
	{
		CurrentYaw = TargetYaw;
		ApplyPose();
		return;
	}

	const bool bOpening = !FMath::IsNearlyZero(TargetYaw);
	if (bOpening)
	{
		PlayDoorSound(OpenSound);
	}

	// 중간에서 방향을 바꾸면 남은 각도만큼만 시간을 쓴다.
	const float FullAngle = FMath::Abs(OpenAngle);
	const float FullDuration = bOpening ? OpenDuration : CloseDuration;
	MotionStartYaw = CurrentYaw;
	MotionTargetYaw = TargetYaw;
	MotionElapsed = 0.0f;
	MotionDuration = FullAngle > UE_KINDA_SMALL_NUMBER
		? FullDuration * FMath::Abs(TargetYaw - CurrentYaw) / FullAngle
		: 0.0f;
	bMoving = true;
	if (MotionDuration <= UE_KINDA_SMALL_NUMBER)
	{
		FinishMotion();
		ApplyPose();
	}
	UpdateTickEnabled();
}

void APDDoorActor::FinishMotion()
{
	bMoving = false;
	CurrentYaw = MotionTargetYaw;
	if (FMath::IsNearlyZero(CurrentYaw))
	{
		PlayDoorSound(CloseSound);
	}
}

void APDDoorActor::ApplyPose()
{
	if (!Hinge)
	{
		return;
	}

	float Yaw = CurrentYaw;
	if (bRattling)
	{
		// 미는 쪽으로만 RattleCount번 튕겼다 닫힌 자세로 돌아온다. 문틀 반대쪽으로는 넘어가지 않는다.
		const float Phase = RattleElapsed / RattleDuration;
		Yaw += RattleSide * RattleAngle * FMath::Abs(FMath::Sin(UE_PI * RattleCount * Phase));
	}
	Hinge->SetRelativeRotation(ClosedHingeRotation * FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw)));
}

void APDDoorActor::PlayDoorSound(USoundBase* Sound) const
{
	if (Sound && DoorMesh)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, DoorMesh->Bounds.Origin);
	}
}

void APDDoorActor::UpdateTickEnabled()
{
	SetActorTickEnabled(bMoving || bRattling);
}

double APDDoorActor::GetServerTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return -1.0;
	}
	if (const AGameStateBase* GameState = World->GetGameState())
	{
		return GameState->GetServerWorldTimeSeconds();
	}
	// GameState가 아직 없으면 서버만 자기 시각을 쓴다. 클라이언트는 비교할 기준이 없어 바로 맞춘다.
	return HasAuthority() ? World->GetTimeSeconds() : -1.0;
}
