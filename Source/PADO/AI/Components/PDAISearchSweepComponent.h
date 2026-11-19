#pragma once

#include "CoreMinimal.h"
#include "AITypes.h"
#include "Components/ActorComponent.h"
#include "PDAISearchSweepComponent.generated.h"

class AAIController;
class ACharacter;
class UPathFollowingComponent;
struct FPathFollowingResult;

/** 마지막 수색 이동이 어떻게 끝났는지. 다음 지점 선택까지의 대기를 정한다. */
enum class EPDAISearchSweepMoveEnd : uint8
{
	None,
	/** 목적지에 도착했다(요청 즉시 도착 포함). 잠깐 멈춘 뒤 다음 지점을 고른다. */
	Reached,
	/** 경로 없음·막힘·경로 이탈. 재시도 간격 뒤 다른 지점을 고른다. */
	Failed,
	/** 외부 정지, 또는 완료 알림 없이 자기 요청이 사라졌다. */
	Interrupted,
	/** 다른 행동의 이동 요청으로 교체됐다. 그 이동이 끝날 때까지 새 수색 이동을 요청하지 않는다. */
	Replaced,
};

/**
 * 수색 단계의 주변 이동(원거리 적·사냥꾼 공용). AIController에 붙이고, 소유자가 수색 상태의 갱신마다 UpdateSearch를 부른다(자체 Tick 없음).
 * 시작·종료 시점, 수색 시간, 재발견 등 행동 전환, 시선·머리 살피기는 소유 컨트롤러·StateTree가 정한다. 이 컴포넌트는 그 사이의 이동만 한다.
 * - 중심은 BeginSearch에서 고정하고 도착한 지점으로 옮기지 않는다.
 * - 중심 반경 안의 도달 가능한 NavMesh 지점 중 같은 층이고 현재 위치·직전 목적지에서 떨어진 곳만 고르며, 완전한 경로로만 간다.
 * - 이동 요청은 ID로 구분한다. 다른 이동이 진행 중이면 새로 요청하지 않고, 끝낼 때도 자기 이동만 멈춘다.
 *   이전 요청의 늦은 완료 알림은 현재 요청 상태를 바꾸지 않는다.
 * - 수색 속도는 시작한 Pawn에만 적용하고, 끝낼 때 그 Pawn에 현재 이동 배율로 되돌린다.
 */
UCLASS(ClassGroup=(PD))
class PADO_API UPDAISearchSweepComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UPDAISearchSweepComponent();

	/**
	 * 소유 컨트롤러의 현재 Pawn으로 주변 이동을 시작한다. InCenter(보통 단서 접근을 마친 발밑)는 EndSearch까지 고정이다.
	 * 같은 Pawn으로 이미 수색 중이면 저장한 기본 속도를 유지하고 중심과 목적지만 새로 정한다. 시작하지 못하면 false.
	 */
	bool BeginSearch(const FVector& InCenter);
	/**
	 * 수색 상태의 갱신마다 부른다. 진행 중인 자기 이동은 다시 요청하지 않고, 도착·실패 뒤 대기를 마치면 제한된 횟수로 다음 지점을 고른다.
	 * bCanStartMove가 false면 대기만 줄이고 새 이동은 요청하지 않는다. 수색 시간은 세지 않는다.
	 */
	void UpdateSearch(float DeltaSeconds, bool bCanStartMove = true);
	/** 자기 이동이 아직 진행 중일 때만 멈추고, 시작한 Pawn의 속도를 되돌리고 상태를 비운다. 여러 번 불러도 된다. */
	void EndSearch();

	bool IsSearching() const { return bSearching; }
	const FVector& GetCenter() const { return Center; }
	TOptional<FVector> GetGoal() const { return Goal; }
	EPDAISearchSweepMoveEnd GetLastMoveEnd() const { return LastMoveEnd; }

	/** 수색 중심에서 다음 수색 지점을 고르는 반경. AcceptanceRadius 이하이면 후보 없음으로 보고 이동하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="0.0", Units="cm"))
	float Radius = 300.0f;
	/** 수색 이동 중 최대 보행 속도. 이동 속도 효과의 배율은 별도로 곱한다. */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="1.0", Units="cm/s"))
	float Speed = 150.0f;
	/** 현재 위치·직전 목적지에서 이보다 가까운 후보는 고르지 않는다(도착 반경의 2배 이상, 반경의 75% 이하로 맞춘다). 현재 위치에서 도착 반경 안의 후보는 이 값과 무관하게 제외한다. */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="0.0", Units="cm"))
	float MinDistance = 150.0f;
	/** 수색 지점 도착 거리(경로 이동의 허용 반경). */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="10.0", Units="cm"))
	float AcceptanceRadius = 50.0f;
	/** 수색 중심과의 높이 차가 이보다 큰 후보(다른 층)는 고르지 않는다. bUseCapsuleHalfHeightAsMaxHeight면 쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="0.0", Units="cm", EditCondition="!bUseCapsuleHalfHeightAsMaxHeight"))
	float MaxHeightDelta = 100.0f;
	/** 같은 층 높이 허용치로 MaxHeightDelta 대신 Pawn 캡슐 반 높이를 쓴다(사냥꾼의 도착 판정과 같은 기준). */
	UPROPERTY(EditDefaultsOnly, Category="Search")
	bool bUseCapsuleHalfHeightAsMaxHeight = false;
	/** 수색 지점에 도착한 뒤 다음 지점을 고르기 전 멈추는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="0.0", Units="s"))
	float PauseSeconds = 0.5f;
	/** 후보가 없거나 이동이 실패·중단·교체된 뒤 다시 고르기까지의 시간. 매 프레임 조회하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Search", meta=(ClampMin="0.1", Units="s"))
	float RetrySeconds = 1.0f;
	/** 한 번 고를 때 NavMesh 후보를 뽑는 최대 횟수. */
	static constexpr int32 MaxCandidateAttempts = 6;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_DEV_AUTOMATION_TESTS
	friend struct FPDSearchSweepTestDriver;
	/** 시험 전용 경로 추종 대역. NavMesh 없는 시험 월드에서 요청 ID·진행 상태·정지를 흉내 낸다. 실제 경로 이동은 검증하지 못한다. */
	struct FMoveDriverForTests
	{
		/** 이동을 요청한다. 성공이면 새 요청 ID, 실패면 InvalidRequest. */
		TFunction<FAIRequestID(const FVector& Goal)> Request;
		/** 경로 추종 컴포넌트에서 진행 중인 요청 ID. 멈춰 있으면 InvalidRequest. */
		TFunction<FAIRequestID()> GetActiveMove;
		/** StopMovement 대역. */
		TFunction<void()> Stop;
	};
	TOptional<FMoveDriverForTests> MoveDriverForTests;
	/** 설정하면 NavMesh 대신 이 함수가 후보 지점을 만든다(후보 검사 규칙은 그대로 적용한다). */
	TFunction<bool(const FVector& Center, float Radius, FVector& OutPoint)> PointSourceForTests;
#endif

private:
	AAIController* GetAIOwner() const;
	float GetHeightTolerance(const ACharacter& Pawn) const;
	bool IsCandidateValid(const FVector& Candidate, const FVector& Feet, float HeightTolerance) const;
	bool PickGoal(const FVector& Feet, float HeightTolerance, FVector& OutGoal) const;
	/** 경로 추종 컴포넌트에서 진행 중인 요청 ID(누가 냈든). 멈춰 있으면 InvalidRequest. */
	FAIRequestID GetActiveMoveID() const;
	bool IsOwnMoveActive() const;
	/** 경로 추종 완료 알림. 현재 자기 요청이 아니면(늦은 알림·다른 행동의 요청) 무시한다. */
	void HandleMoveFinished(FAIRequestID RequestID, const FPathFollowingResult& Result);
	void FinishGoal(EPDAISearchSweepMoveEnd End);
	void ApplySpeed(ACharacter& Pawn);
	void RestoreSpeed();

	bool bSearching = false;
	FVector Center = FVector::ZeroVector;
	TOptional<FVector> Goal;
	TOptional<FVector> PreviousGoal;
	FAIRequestID MoveRequestID = FAIRequestID::InvalidRequest;
	/** 남은 대기 시간. 0이 되기 전에는 후보를 조회하지 않는다. */
	float WaitSeconds = 0.0f;
	EPDAISearchSweepMoveEnd LastMoveEnd = EPDAISearchSweepMoveEnd::None;
	/** 수색을 시작한 Pawn. 빙의가 바뀌면 새 Pawn의 이동·속도를 건드리지 않는다. */
	TWeakObjectPtr<ACharacter> SearchPawn;
	/** 수색 속도 적용 전 기본 보행 속도(이동 배율 제외). */
	TOptional<float> SavedBaseWalkSpeed;
	TWeakObjectPtr<UPathFollowingComponent> BoundPathFollowing;
	FDelegateHandle MoveFinishedHandle;
};
