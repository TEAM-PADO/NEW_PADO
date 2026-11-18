#include "PDAISearchSweepComponent.h"

#include "AIController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "PADO/Character/PDCharacterBase.h"

UPDAISearchSweepComponent::UPDAISearchSweepComponent()
{
	// 소유 컨트롤러·StateTree가 수색 상태에서만 갱신한다.
	PrimaryComponentTick.bCanEverTick = false;
}

void UPDAISearchSweepComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndSearch();
	Super::EndPlay(EndPlayReason);
}

AAIController* UPDAISearchSweepComponent::GetAIOwner() const
{
	return Cast<AAIController>(GetOwner());
}

bool UPDAISearchSweepComponent::BeginSearch(const FVector& InCenter)
{
	AAIController* AI = GetAIOwner();
	ACharacter* Pawn = AI ? Cast<ACharacter>(AI->GetPawn()) : nullptr;
	if (!AI || !AI->HasAuthority() || !IsValid(Pawn) || !Pawn->GetCharacterMovement()) return false;
	if (bSearching && SearchPawn.Get() != Pawn) EndSearch();
	if (bSearching)
	{
		// 같은 Pawn으로 다시 시작하면 저장한 기본 속도를 유지한다(수색 속도를 기본 속도로 저장하지 않는다).
		if (IsOwnMoveActive())
		{
#if WITH_DEV_AUTOMATION_TESTS
			if (MoveDriverForTests) MoveDriverForTests->Stop();
			else
#endif
			AI->StopMovement();
		}
	}
	else if (UPathFollowingComponent* PathFollowing = AI->GetPathFollowingComponent())
	{
		MoveFinishedHandle = PathFollowing->OnRequestFinished.AddUObject(this, &ThisClass::HandleMoveFinished);
		BoundPathFollowing = PathFollowing;
	}
	bSearching = true;
	SearchPawn = Pawn;
	Center = InCenter;
	Goal.Reset();
	PreviousGoal.Reset();
	MoveRequestID = FAIRequestID::InvalidRequest;
	WaitSeconds = 0.0f;
	LastMoveEnd = EPDAISearchSweepMoveEnd::None;
	ApplySpeed(*Pawn);
	return true;
}

void UPDAISearchSweepComponent::EndSearch()
{
	if (!bSearching) return;
	// 자기 이동이 아직 진행 중일 때만 멈춘다. 다른 행동이 낸 이동과 바뀐 Pawn의 이동은 그대로 둔다.
	AAIController* AI = GetAIOwner();
	if (AI && AI->GetPawn() == SearchPawn.Get() && IsOwnMoveActive())
	{
#if WITH_DEV_AUTOMATION_TESTS
		if (MoveDriverForTests) MoveDriverForTests->Stop();
		else
#endif
		AI->StopMovement();
	}
	if (UPathFollowingComponent* PathFollowing = BoundPathFollowing.Get())
	{
		PathFollowing->OnRequestFinished.Remove(MoveFinishedHandle);
	}
	BoundPathFollowing.Reset();
	MoveFinishedHandle.Reset();
	RestoreSpeed();
	bSearching = false;
	SearchPawn.Reset();
	Goal.Reset();
	PreviousGoal.Reset();
	MoveRequestID = FAIRequestID::InvalidRequest;
	WaitSeconds = 0.0f;
	LastMoveEnd = EPDAISearchSweepMoveEnd::None;
}

void UPDAISearchSweepComponent::UpdateSearch(const float DeltaSeconds, const bool bCanStartMove)
{
	if (!bSearching) return;
	AAIController* AI = GetAIOwner();
	ACharacter* Pawn = SearchPawn.Get();
	// 빙의가 바뀌었거나 몸이 사라졌으면 이전 수색만 정리한다. 새 Pawn의 이동·속도는 건드리지 않는다.
	if (!AI || !IsValid(Pawn) || AI->GetPawn() != Pawn)
	{
		EndSearch();
		return;
	}
	if (Goal.IsSet())
	{
		// 진행 중인 자기 이동은 다시 요청하지 않는다.
		if (IsOwnMoveActive()) return;
		// 완료 알림 없이 자기 요청이 사라졌다. 중단으로 보고 재시도 간격 뒤 다시 고른다.
		FinishGoal(EPDAISearchSweepMoveEnd::Interrupted);
		return;
	}
	if (WaitSeconds > 0.0f)
	{
		WaitSeconds -= FMath::Max(0.0f, DeltaSeconds);
		if (WaitSeconds > KINDA_SMALL_NUMBER) return;
		WaitSeconds = 0.0f;
	}
	if (!bCanStartMove) return;
	// 다른 행동의 이동이 진행 중이면 요청하지 않는다(새 요청이 그 이동을 취소한다). 그 이동이 끝난 뒤의 갱신에서 고른다.
	if (GetActiveMoveID().IsValid()) return;

	const float HeightTolerance = GetHeightTolerance(*Pawn);
	FVector NewGoal;
	if (!PickGoal(Pawn->GetNavAgentLocation(), HeightTolerance, NewGoal))
	{
		WaitSeconds = FMath::Max(0.1f, RetrySeconds);
		return;
	}

	FAIRequestID IssuedID = FAIRequestID::InvalidRequest;
	bool bAlreadyAtGoal = false;
#if WITH_DEV_AUTOMATION_TESTS
	if (MoveDriverForTests) IssuedID = MoveDriverForTests->Request(NewGoal);
	else
#endif
	{
		// 완전한 경로가 있는 지점만 간다. 부분 경로 끝은 다른 층·막힌 곳일 수 있다.
		const EPathFollowingRequestResult::Type Result = AI->MoveToLocation(NewGoal, AcceptanceRadius,
			false, true, false, true, TSubclassOf<UNavigationQueryFilter>(), false);
		if (Result == EPathFollowingRequestResult::RequestSuccessful) IssuedID = AI->GetCurrentMoveRequestID();
		bAlreadyAtGoal = Result == EPathFollowingRequestResult::AlreadyAtGoal;
	}
	if (IssuedID.IsValid())
	{
		Goal = NewGoal;
		MoveRequestID = IssuedID;
		return;
	}
	// 요청 즉시 끝났다(경로 없음·이미 도착). 같은 지점을 바로 다시 고르지 않는다.
	PreviousGoal = NewGoal;
	LastMoveEnd = bAlreadyAtGoal ? EPDAISearchSweepMoveEnd::Reached : EPDAISearchSweepMoveEnd::Failed;
	WaitSeconds = bAlreadyAtGoal ? FMath::Max(0.0f, PauseSeconds) : FMath::Max(0.1f, RetrySeconds);
}

void UPDAISearchSweepComponent::HandleMoveFinished(const FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	// 이전 요청의 늦은 알림과 다른 행동의 요청 완료는 현재 상태를 바꾸지 않는다.
	if (!bSearching || !Goal.IsSet() || !MoveRequestID.IsValid() || !RequestID.IsEquivalent(MoveRequestID)) return;
	// 부분 경로를 허용하지 않으므로 성공은 목적지 도착이다.
	if (Result.IsSuccess()) FinishGoal(EPDAISearchSweepMoveEnd::Reached);
	else if (Result.HasFlag(FPathFollowingResultFlags::NewRequest)) FinishGoal(EPDAISearchSweepMoveEnd::Replaced);
	else if (Result.IsInterrupted() || Result.Code == EPathFollowingResult::Aborted) FinishGoal(EPDAISearchSweepMoveEnd::Interrupted);
	else FinishGoal(EPDAISearchSweepMoveEnd::Failed);
}

void UPDAISearchSweepComponent::FinishGoal(const EPDAISearchSweepMoveEnd End)
{
	PreviousGoal = Goal;
	Goal.Reset();
	MoveRequestID = FAIRequestID::InvalidRequest;
	LastMoveEnd = End;
	WaitSeconds = End == EPDAISearchSweepMoveEnd::Reached ? FMath::Max(0.0f, PauseSeconds) : FMath::Max(0.1f, RetrySeconds);
}

FAIRequestID UPDAISearchSweepComponent::GetActiveMoveID() const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (MoveDriverForTests) return MoveDriverForTests->GetActiveMove();
#endif
	const AAIController* AI = GetAIOwner();
	return AI && AI->GetMoveStatus() != EPathFollowingStatus::Idle ? AI->GetCurrentMoveRequestID() : FAIRequestID::InvalidRequest;
}

bool UPDAISearchSweepComponent::IsOwnMoveActive() const
{
	return MoveRequestID.IsValid() && GetActiveMoveID() == MoveRequestID;
}

float UPDAISearchSweepComponent::GetHeightTolerance(const ACharacter& Pawn) const
{
	if (bUseCapsuleHalfHeightAsMaxHeight)
	{
		if (const UCapsuleComponent* Capsule = Pawn.GetCapsuleComponent()) return Capsule->GetScaledCapsuleHalfHeight();
	}
	return FMath::Max(0.0f, MaxHeightDelta);
}

bool UPDAISearchSweepComponent::IsCandidateValid(const FVector& Candidate, const FVector& Feet, const float HeightTolerance) const
{
	const float SearchRadius = FMath::Max(0.0f, Radius);
	const float Accept = FMath::Max(0.0f, AcceptanceRadius);
	// 반경이 도착 허용 거리 이하이면 고를 수 있는 지점이 사실상 없다. 후보 없음으로 처리한다.
	if (SearchRadius <= Accept) return false;
	// 이동 간격은 도착 허용 거리의 두 배 이상을 원하지만, 반경이 작아도 후보가 남도록 반경의 75%로 제한한다.
	const float MinSpacing = FMath::Min(FMath::Max(MinDistance, Accept * 2.0f), SearchRadius * 0.75f);
	if (FVector::DistSquared2D(Candidate, Center) > FMath::Square(SearchRadius + 1.0f)) return false;
	// 위아래로 겹친 다른 층은 고르지 않는다.
	if (FMath::Abs(Candidate.Z - Center.Z) > HeightTolerance) return false;
	// 도착 허용 거리 안의 지점은 요청하자마자 도착으로 끝나 실제로 움직이지 않는다. 위 75% 제한과 무관하게 제외한다.
	if (FVector::DistSquared2D(Candidate, Feet) <= FMath::Square(Accept)) return false;
	if (FVector::DistSquared2D(Candidate, Feet) < FMath::Square(MinSpacing)) return false;
	return !PreviousGoal.IsSet() || FVector::DistSquared2D(Candidate, PreviousGoal.GetValue()) >= FMath::Square(MinSpacing);
}

bool UPDAISearchSweepComponent::PickGoal(const FVector& Feet, const float HeightTolerance, FVector& OutGoal) const
{
	const float SearchRadius = FMath::Max(0.0f, Radius);
	// 반경이 도착 허용 거리 이하이면 조회하지 않고 후보 없음으로 처리한다(재시도 간격 뒤 다시 확인).
	if (SearchRadius <= FMath::Max(0.0f, AcceptanceRadius)) return false;
	const AAIController* AI = GetAIOwner();
	for (int32 Attempt = 0; Attempt < MaxCandidateAttempts; ++Attempt)
	{
		FVector Candidate;
#if WITH_DEV_AUTOMATION_TESTS
		if (PointSourceForTests)
		{
			if (!PointSourceForTests(Center, SearchRadius, Candidate)) continue;
		}
		else
#endif
		// 중심에서 NavMesh로 도달 가능한 지점만 뽑는다. 이동 요청과 같은 필터를 쓴다. NavMesh가 없으면 후보가 없다.
		if (!UNavigationSystemV1::K2_GetRandomReachablePointInRadius(GetWorld(), Center, Candidate, SearchRadius,
			nullptr, AI ? AI->GetDefaultNavigationFilterClass() : TSubclassOf<UNavigationQueryFilter>())) continue;
		if (!IsCandidateValid(Candidate, Feet, HeightTolerance)) continue;
		OutGoal = Candidate;
		return true;
	}
	return false;
}

void UPDAISearchSweepComponent::ApplySpeed(ACharacter& Pawn)
{
	UCharacterMovementComponent* Movement = Pawn.GetCharacterMovement();
	if (!Movement) return;
	const APDCharacterBase* Body = Cast<APDCharacterBase>(&Pawn);
	const float Scale = Body ? FMath::Max(Body->GetMoveSpeedScale(), KINDA_SMALL_NUMBER) : 1.0f;
	// 이동 배율을 뺀 기본 속도를 한 번만 저장한다. 배율은 적용·복원 시점의 값을 곱한다(중복 적용하지 않는다).
	if (!SavedBaseWalkSpeed.IsSet()) SavedBaseWalkSpeed = Movement->MaxWalkSpeed / Scale;
	Movement->MaxWalkSpeed = FMath::Max(1.0f, Speed) * Scale;
}

void UPDAISearchSweepComponent::RestoreSpeed()
{
	ACharacter* Pawn = SearchPawn.Get();
	UCharacterMovementComponent* Movement = IsValid(Pawn) ? Pawn->GetCharacterMovement() : nullptr;
	if (Movement && SavedBaseWalkSpeed.IsSet())
	{
		const APDCharacterBase* Body = Cast<APDCharacterBase>(Pawn);
		const float Scale = Body ? FMath::Max(Body->GetMoveSpeedScale(), KINDA_SMALL_NUMBER) : 1.0f;
		Movement->MaxWalkSpeed = SavedBaseWalkSpeed.GetValue() * Scale;
	}
	SavedBaseWalkSpeed.Reset();
}
