#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "AI/Components/PDAISearchSweepComponent.h"
#include "Navigation/PathFollowingComponent.h"

/**
 * 수색 이동 컴포넌트 시험용 대역. NavMesh 없는 시험 월드에서 후보 지점과 경로 추종(요청 ID·진행 상태·정지·완료 알림)을 흉내 낸다.
 * 컴포넌트의 상태 처리만 확인한다. 실제 경로 이동·도착, 경로 추종 컴포넌트의 교체·완료 알림 순서는 실행 검증이 필요하다.
 * 컴포넌트보다 먼저 사라지지 않게 시험 월드를 없앤 뒤까지 유지한다(EndPlay 정리가 Stop을 부를 수 있다).
 */
struct FPDSearchSweepTestDriver
{
	/** 후보 공급 순서. 소진되면 후보 없음이다. */
	TArray<FVector> Candidates;
	int32 SourceCalls = 0;
	/** 경로 추종 컴포넌트에서 진행 중인 요청(누가 냈든). */
	FAIRequestID Active = FAIRequestID::InvalidRequest;
	TArray<FVector> Requests;
	int32 Stops = 0;
	bool bFailRequests = false;
	uint32 NextID = 100;
	UPDAISearchSweepComponent* Sweep = nullptr;

	void Install(UPDAISearchSweepComponent& InSweep)
	{
		Sweep = &InSweep;
		InSweep.PointSourceForTests = [this](const FVector&, float, FVector& OutPoint)
		{
			++SourceCalls;
			if (Candidates.IsEmpty()) return false;
			OutPoint = Candidates[0];
			Candidates.RemoveAt(0);
			return true;
		};
		UPDAISearchSweepComponent::FMoveDriverForTests Driver;
		Driver.Request = [this](const FVector& Goal)
		{
			if (bFailRequests) return FAIRequestID(FAIRequestID::InvalidRequest);
			// 새 요청은 진행 중인 요청을 교체한다(교체 알림은 시험에서 Finish로 따로 보낸다).
			Requests.Add(Goal);
			Active = FAIRequestID(NextID++);
			return Active;
		};
		Driver.GetActiveMove = [this]() { return Active; };
		Driver.Stop = [this]()
		{
			++Stops;
			const FAIRequestID Stopped = Active;
			Active = FAIRequestID::InvalidRequest;
			if (Sweep && Stopped.IsValid()) Sweep->HandleMoveFinished(Stopped, FPathFollowingResult(EPathFollowingResult::Aborted,
				FPathFollowingResultFlags::UserAbort));
		};
		InSweep.MoveDriverForTests = MoveTemp(Driver);
	}

	/** 다른 행동이 이동을 요청해 진행 중인 수색 이동을 교체한다. */
	void ReplaceWithOtherMove(const FAIRequestID OtherID)
	{
		const FAIRequestID Replaced = Active;
		Active = OtherID;
		if (Sweep && Replaced.IsValid()) Sweep->HandleMoveFinished(Replaced, FPathFollowingResult(EPathFollowingResult::Aborted,
			FPathFollowingResultFlags::NewRequest));
	}

	/** 요청 ID의 완료 알림을 보낸다. 진행 중인 요청이면 멈춘 상태로 바꾼다. */
	void Finish(const FAIRequestID RequestID, const FPathFollowingResult& Result)
	{
		if (Active == RequestID) Active = FAIRequestID::InvalidRequest;
		if (Sweep) Sweep->HandleMoveFinished(RequestID, Result);
	}

	// 컴포넌트 내부 값 읽기(시험 전용 friend).
	TOptional<FVector> PreviousGoal() const { return Sweep->PreviousGoal; }
	float WaitSeconds() const { return Sweep->WaitSeconds; }
	FAIRequestID MoveRequestID() const { return Sweep->MoveRequestID; }
	bool IsCandidateValid(const FVector& Candidate, const FVector& Feet) const
	{
		const ACharacter* Pawn = Sweep->SearchPawn.Get();
		return Pawn && Sweep->IsCandidateValid(Candidate, Feet, Sweep->GetHeightTolerance(*Pawn));
	}
	void SetPreviousGoal(const TOptional<FVector>& Goal) { Sweep->PreviousGoal = Goal; }
};

#endif
