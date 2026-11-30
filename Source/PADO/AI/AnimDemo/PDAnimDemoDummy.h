// 포함 기능
// - 애니메이션 시연용 임시 더미. 적 AI와 무관하며 ASC·체력·인벤토리가 없다
// - 확인 주기마다 가장 가까운 플레이어와의 거리를 재서, 행동 배열 앞쪽부터 조건이 맞는 첫 행동을 고른다
// - 행동은 단계(몽타주 + 이동) 목록이다. 단계를 순서대로 이어 재생하고, 이음새는 다음 몽타주의 블렌드 인으로 섞인다
// - 단계 이동: 없음 / 달리기 돌진(속도·최대 거리·최대 시간) / 점프 돌진(정한 거리 또는 플레이어 위치, 착지하면 다음 단계)
//   점프 궤적은 높이만 정하거나, 높이와 도착 시간을 정해 그에 맞는 중력을 점프 동안만 적용한다
// - 행동별 재사용 대기, 행동 사이의 공통 쉬는 시간, 플레이어 쪽 회전(단계마다 재생 중 회전 여부)
// - 복제하지 않는다. 접속자마다 각자 거리를 재서 몽타주를 재생한다
//   회전과 실제 이동은 서버(단독 플레이 포함)만 하고, 클라이언트는 복제된 위치로 이동 단계가 끝났는지만 판단한다
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimEnums.h"
#include "GameFramework/Character.h"
#include "PDAnimDemoDummy.generated.h"

class UAnimMontage;

/** 단계 동안 더미를 움직이는 방식. */
UENUM(BlueprintType)
enum class EPDAnimDemoMoveType : uint8
{
	/** 움직이지 않는다. 몽타주의 루트 모션은 그대로 적용된다. */
	None,
	/** 정한 속도로 달린다. 최대 거리나 최대 시간을 다 쓰면 다음 단계로 넘어간다. */
	RunCharge,
	/** 단계가 시작될 때 뛰어오르고 착지하면 다음 단계로 넘어간다. */
	JumpCharge,
};

/** 점프 돌진이 떨어질 곳. */
UENUM(BlueprintType)
enum class EPDAnimDemoJumpTarget : uint8
{
	/** 바라보는 쪽으로 정한 수평 거리만큼 뛴다. */
	FixedDistance,
	/** 뛰는 순간의 플레이어 위치(캡슐이 맞닿는 곳)로 뛴다. */
	PlayerLocation,
};

/** 점프 돌진의 궤적을 무엇으로 정할지. */
UENUM(BlueprintType)
enum class EPDAnimDemoJumpTiming : uint8
{
	/** 높이만 정한다. 체공 시간은 높이와 현재 중력으로 정해지고, 앞으로 가는 속도는 거리 ÷ 체공 시간이다. */
	HeightOnly,
	/** 높이와 도착 시간을 정한다. 앞으로 가는 속도는 거리 ÷ 도착 시간이고, 그 높이·시간에 맞는 중력을 점프 동안만 적용한다. */
	HeightAndArrivalTime,
};

/** 행동 안에서 차례로 재생되는 단계 하나. */
USTRUCT(BlueprintType)
struct FPDAnimDemoStep
{
	GENERATED_BODY()

	/** 이 단계에서 재생할 몽타주. 블렌드 인 설정이 앞 단계와의 이음새 블렌드가 된다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo")
	TObjectPtr<UAnimMontage> Montage = nullptr;

	/** 이 단계 동안의 이동. 이동이 있으면 그동안 몽타주 루트 모션은 무시하고, 몽타주가 먼저 끝나면 다시 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo")
	EPDAnimDemoMoveType MoveType = EPDAnimDemoMoveType::None;

	/** 이 단계 동안 플레이어 쪽으로 돈다. 달리기 돌진에서는 플레이어를 따라 꺾이고, 끄면 시작 방향으로 직진한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo")
	bool bRotateDuringStep = false;

	/** 이 단계 동안 도는 속도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo", meta = (EditCondition = "bRotateDuringStep", ClampMin = "0", Units = "deg/s"))
	float TurnRate = 180.0f;

	/** 달리는 속도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo|RunCharge", meta = (EditCondition = "MoveType == EPDAnimDemoMoveType::RunCharge", EditConditionHides, ClampMin = "1", Units = "cm/s"))
	float RunSpeed = 900.0f;

	/** 이 거리(수평)를 달리면 다음 단계로 넘어간다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo|RunCharge", meta = (EditCondition = "MoveType == EPDAnimDemoMoveType::RunCharge", EditConditionHides, ClampMin = "1", Units = "cm"))
	float RunMaxDistance = 1000.0f;

	/** 이 시간 동안 달리면 거리를 다 쓰지 않아도 다음 단계로 넘어간다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo|RunCharge", meta = (EditCondition = "MoveType == EPDAnimDemoMoveType::RunCharge", EditConditionHides, ClampMin = "0.05", Units = "s"))
	float RunMaxTime = 3.0f;

	/** 떨어질 곳. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo|JumpCharge", meta = (EditCondition = "MoveType == EPDAnimDemoMoveType::JumpCharge", EditConditionHides))
	EPDAnimDemoJumpTarget JumpTarget = EPDAnimDemoJumpTarget::FixedDistance;

	/** 정한 거리로 뛸 때의 수평 거리. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo|JumpCharge", meta = (EditCondition = "MoveType == EPDAnimDemoMoveType::JumpCharge && JumpTarget == EPDAnimDemoJumpTarget::FixedDistance", EditConditionHides, ClampMin = "0", Units = "cm"))
	float JumpDistance = 600.0f;

	/** 뛰는 곳에서 가장 높이 올라가는 높이. 떨어질 곳이 더 높으면 그보다 조금 높게 올린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo|JumpCharge", meta = (EditCondition = "MoveType == EPDAnimDemoMoveType::JumpCharge", EditConditionHides, ClampMin = "1", Units = "cm"))
	float JumpHeight = 250.0f;

	/** 궤적을 높이만으로 정할지, 높이와 도착 시간으로 정할지. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo|JumpCharge", meta = (EditCondition = "MoveType == EPDAnimDemoMoveType::JumpCharge", EditConditionHides))
	EPDAnimDemoJumpTiming JumpTiming = EPDAnimDemoJumpTiming::HeightOnly;

	/** 뛰어서 떨어질 곳에 닿기까지의 시간. 짧을수록 점프 동안의 중력이 세진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo|JumpCharge", meta = (EditCondition = "MoveType == EPDAnimDemoMoveType::JumpCharge && JumpTiming == EPDAnimDemoJumpTiming::HeightAndArrivalTime", EditConditionHides, ClampMin = "0.1", Units = "s"))
	float JumpArrivalTime = 1.0f;
};

/** 더미가 고를 수 있는 행동 하나. */
USTRUCT(BlueprintType)
struct FPDAnimDemoAction
{
	GENERATED_BODY()

	/** 가장 가까운 플레이어가 이 거리 이하일 때 고른다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo", meta = (ClampMin = "0", Units = "cm"))
	float MaxDistance = 300.0f;

	/** 차례로 재생할 단계. 비어 있거나 몽타주가 빠진 단계가 있으면 이 행동은 건너뛴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo", meta = (TitleProperty = "Montage"))
	TArray<FPDAnimDemoStep> Steps;

	/** 이 행동(마지막 단계)이 끝난 뒤 다시 고를 수 있을 때까지의 시간. 그동안 조건이 맞는 다음 순위 행동은 고를 수 있다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AnimDemo", meta = (ClampMin = "0", Units = "s"))
	float Cooldown = 0.0f;
};

/**
 * 거리에 따라 몽타주 단계를 이어 재생하는 애니메이션 시연용 더미.
 * 메시·애님 BP는 이 클래스를 부모로 만든 BP에서 넣는다. 애님 BP에는 몽타주가 쓰는 슬롯이 있어야 한다.
 */
UCLASS(Blueprintable)
class PADO_API APDAnimDemoDummy : public ACharacter
{
	GENERATED_BODY()

public:
	APDAnimDemoDummy(const FObjectInitializer& ObjectInitializer);

	virtual void Tick(float DeltaSeconds) override;
	virtual void Landed(const FHitResult& Hit) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 플레이어와의 거리를 재는 주기. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|AnimDemo", meta = (ClampMin = "0.02", Units = "s"))
	float CheckInterval = 0.2f;

	/** 배열 앞쪽이 우선순위가 높다. 거리 조건이 맞고 재사용 대기가 끝난 첫 행동을 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|AnimDemo")
	TArray<FPDAnimDemoAction> Actions;

	/** 행동이 끝난 뒤 다음 행동을 고르기까지 쉬는 시간. 모든 행동에 공통이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|AnimDemo", meta = (ClampMin = "0", Units = "s"))
	float DelayBetweenActions = 0.5f;

	/** 행동을 쉬는 동안 가장 가까운 플레이어 쪽으로 몸을 돌린다(수평 회전만). 행동 중 회전은 단계마다 정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|AnimDemo")
	bool bFacePlayer = true;

	/** 행동을 쉬는 동안 플레이어 쪽으로 도는 속도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|AnimDemo", meta = (EditCondition = "bFacePlayer", ClampMin = "0", Units = "deg/s"))
	float TurnRate = 180.0f;

private:
	void CheckActions();
	bool IsActionPlayable(const FPDAnimDemoAction& Action) const;
	APawn* FindClosestPlayerPawn(double& OutDistance) const;

	/** 단계를 시작한다. 몽타주 재생에 실패하면 false. */
	bool StartStep(int32 StepIndex);
	bool PlayStepMontage();
	void BeginStepMovement(const FPDAnimDemoStep& Step);
	void LaunchJump(const FPDAnimDemoStep& Step);
	void TickStepMovement(const FPDAnimDemoStep& Step);
	/** 다음 단계로 넘어간다. 마지막 단계였으면 행동을 끝낸다. 이동 조건으로 끝나 몽타주가 아직 재생 중이면 bMontageStillPlaying을 켠다. */
	void AdvanceStep(bool bMontageStillPlaying);
	void FinishAction(bool bStopMontage);
	void EndStepMovement();
	void RotateToward(const APawn* Target, float DeltaSeconds, float Rate);

	const FPDAnimDemoStep* GetActiveStep() const;

	/** 몽타주 블렌드 아웃이 시작되면 그 단계의 몽타주가 끝난 것으로 본다. 다음 몽타주가 이어서 섞여 들어올 수 있게 하기 위해서다. */
	void OnStepMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 PlaySerial);

	FTimerHandle CheckTimer;

	/** 행동마다 다시 고를 수 있게 되는 월드 시각. */
	TArray<double> ActionReadyTimes;

	/** 재생에 실패한 행동. 같은 경고를 반복하지 않도록 이후에는 건너뛴다. */
	TSet<int32> FailedActionIndices;

	double NextActionTime = 0.0;
	int32 ActiveActionIndex = INDEX_NONE;
	int32 ActiveStepIndex = INDEX_NONE;
	TWeakObjectPtr<APawn> FacingTarget;

	/** 몽타주를 재생할 때마다 늘린다. 다음 몽타주에 밀려 끝난 이전 몽타주의 블렌드 아웃 알림을 걸러낸다. */
	int32 MontagePlaySerial = 0;
	TWeakObjectPtr<UAnimMontage> ActiveStepMontage;

	/** 이번 단계에 아직 끝나지 않은 이동이 있는지. 실제 이동은 서버만 하고, 클라이언트는 복제된 위치로 끝을 판단한다. */
	bool bStepMovementActive = false;
	double StepStartTime = 0.0;
	FVector StepStartLocation = FVector::ZeroVector;
	FVector ChargeDirection = FVector::ForwardVector;
	double JumpSafetyEndTime = 0.0;

	/** 이동 단계 동안 바꿔 둔 값. 단계가 끝나면 되돌린다. */
	bool bRootMotionModeOverridden = false;
	TEnumAsByte<ERootMotionMode::Type> SavedRootMotionMode = ERootMotionMode::RootMotionFromMontagesOnly;
	bool bWalkSpeedOverridden = false;
	float SavedMaxWalkSpeed = 0.0f;
	bool bGravityScaleOverridden = false;
	float SavedGravityScale = 1.0f;
};
