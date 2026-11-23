#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/Interface/PDInteractable.h"
#include "PDDoorActor.generated.h"

class UCurveFloat;
class USceneComponent;
class USoundBase;
class UStaticMeshComponent;

/** 문이 어느 쪽으로 열리는지다. */
UENUM(BlueprintType)
enum class EPDDoorOpenDirection : uint8
{
	/** 상호작용한 사람의 반대쪽으로 밀어서 연다. 양쪽에서 열 수 있다. */
	AwayFromOpener,
	/** 열림 각도의 부호 방향으로만 연다. */
	Fixed,
};

/** 서버가 정한 문 상태다. 두 값이 함께 도착하도록 묶어 복제한다. */
USTRUCT()
struct FPDDoorReplicatedState
{
	GENERATED_BODY()

	/** 0이면 닫힘이고, 열림이면 경첩 회전 방향(+1/-1)이다. */
	UPROPERTY()
	int8 OpenSide = 0;

	/** 상태가 바뀐 서버 시각이다. 늦게 받은 쪽이 이미 끝난 움직임을 연출 없이 맞추는 데 쓴다. */
	UPROPERTY()
	double ChangedServerTime = 0.0;
};

/**
 * 상호작용으로 여닫는 여닫이문이다. 잠긴 문을 열려고 하면 미는 쪽으로 조금 덜컹거린다.
 *
 * 열림·잠금은 서버가 정해 복제하고, 회전은 각 머신이 움직이는 동안만 Tick으로 재생한다.
 * BP 뷰포트에서 Hinge를 경첩 위치로 옮기고 DoorMesh를 그 아래에 맞춘다. Hinge의 Z축이 회전축이고,
 * 에디터에 놓인 자세가 닫힌 자세다. 메시·소리·각도·시간은 BP나 배치한 인스턴스의 디테일 패널에서 정한다.
 */
UCLASS(Blueprintable)
class PADO_API APDDoorActor : public AActor, public IPDInteractable
{
	GENERATED_BODY()

public:
	APDDoorActor();

	virtual void PostInitializeComponents() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;

	/** 열려 있으면 닫고, 닫혀 있으면 연다. 잠긴 문은 열리지 않고 덜컹거린다. */
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

	/** 열려 있거나 열리는 중인가. */
	UFUNCTION(BlueprintPure, Category = "PD|Door")
	bool IsOpen() const { return DoorState.OpenSide != 0; }

	UFUNCTION(BlueprintPure, Category = "PD|Door")
	bool IsLocked() const { return bLocked; }

	/**
	 * 문을 열거나 닫는다. 잠금과 무관하게 동작하므로 퀘스트·스위치·연출이 쓴다.
	 * OpenedBy는 '반대쪽으로 열기'의 기준이다. 비우면 열림 각도의 부호 방향으로 연다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Door")
	void SetOpen(bool bNewOpen, AActor* OpenedBy = nullptr);

	/** 잠그거나 푼다. 잠금은 여는 것만 막으므로 열린 채 잠긴 문도 닫을 수는 있다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Door")
	void SetLocked(bool bNewLocked);

protected:
	/** 액터 기준점이다. 문틀과 경첩이 여기에 붙는다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Door")
	TObjectPtr<USceneComponent> DoorRoot;

	/** 문틀 메시다. 벽에 문틀이 이미 있으면 비워 둔다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Door")
	TObjectPtr<UStaticMeshComponent> FrameMesh;

	/** 회전축이다. 경첩 위치에 두며 자기 Z축을 중심으로 돈다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Door")
	TObjectPtr<USceneComponent> Hinge;

	/** 움직이는 문짝이다. Hinge 아래에 붙는다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Door")
	TObjectPtr<UStaticMeshComponent> DoorMesh;

private:
	UFUNCTION()
	void OnRep_DoorState();

	/** 덜컹거림은 지나가는 연출이라 신뢰성 없이 보낸다. 서버(호스트)에서도 실행된다. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastRattle(int8 Side);

	/** 서버에서 상태를 바꾸고 복제한다. 서버는 OnRep이 불리지 않으므로 직접 반영한다. */
	void SetOpenSide(int8 NewOpenSide);

	/** 복제된 상태를 이 머신의 문 자세에 반영한다. */
	void ApplyDoorState();

	/**
	 * 열 방향(+1/-1)이다. 아직 덜 닫힌 문은 열려 있던 쪽으로 다시 연다.
	 * 반대쪽 열기에서는 닫힌 자세에서 + 회전이 문짝을 미는 방향과 연 사람의 위치를 비교한다.
	 */
	int8 ResolveOpenSide(const AActor* OpenedBy) const;

	void StartMotion(float TargetYaw);
	void FinishMotion();
	void ApplyPose();
	void PlayDoorSound(USoundBase* Sound) const;
	void UpdateTickEnabled();
	double GetServerTime() const;

	/** 시작할 때 잠겨 있는가. 플레이 중에는 SetLocked로 바꾼다. */
	UPROPERTY(EditAnywhere, Replicated, Category = "PD|Door", meta = (AllowPrivateAccess = "true"))
	bool bLocked = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Door", meta = (AllowPrivateAccess = "true"))
	EPDDoorOpenDirection OpenDirection = EPDDoorOpenDirection::AwayFromOpener;

	/**
	 * 완전히 열렸을 때 경첩의 회전량이다. 반대쪽 열기에서는 크기만 쓰고,
	 * 한쪽 열기에서는 부호가 방향이다.
	 */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Door|Motion",
		meta = (AllowPrivateAccess = "true", ClampMin = "-180.0", ClampMax = "180.0", Units = "deg"))
	float OpenAngle = 90.0f;

	/** 닫힘에서 끝까지 여는 데 걸리는 시간이다. 중간에서 시작하면 남은 각도만큼 줄어든다. */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Door|Motion",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "s"))
	float OpenDuration = 0.8f;

	/** 끝까지 열린 문을 닫는 데 걸리는 시간이다. 중간에서 시작하면 남은 각도만큼 줄어든다. */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Door|Motion",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "s"))
	float CloseDuration = 0.8f;

	/**
	 * 움직임의 가감속이다. 가로축은 진행률 0~1, 세로축은 출발 자세(0)에서 도착 자세(1)까지다.
	 * 시간은 위 두 값이 정한다. 비우면 부드럽게 출발해 부드럽게 멈춘다.
	 */
	UPROPERTY(EditAnywhere, Category = "PD|Door|Motion", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCurveFloat> MotionCurve;

	/** 잠긴 문이 미는 쪽으로 튕기는 최대 각도다. */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Door|Rattle",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", ClampMax = "45.0", Units = "deg"))
	float RattleAngle = 2.0f;

	/** 덜컹거림 한 번의 길이다. 이 동안 다시 상호작용해도 무시한다. */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Door|Rattle",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0", Units = "s"))
	float RattleDuration = 0.4f;

	/** 덜컹거림 한 번에 몇 번 튕기는지다. */
	UPROPERTY(
		EditAnywhere,
		Category = "PD|Door|Rattle",
		meta = (AllowPrivateAccess = "true", ClampMin = "1", UIMax = "10"))
	int32 RattleCount = 3;

	/** 열기 시작할 때 낸다. */
	UPROPERTY(EditAnywhere, Category = "PD|Door|Sound", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USoundBase> OpenSound;

	/** 완전히 닫혔을 때 낸다. */
	UPROPERTY(EditAnywhere, Category = "PD|Door|Sound", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USoundBase> CloseSound;

	/** 잠긴 문이 덜컹거릴 때 낸다. */
	UPROPERTY(EditAnywhere, Category = "PD|Door|Sound", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USoundBase> LockedSound;

	UPROPERTY(ReplicatedUsing = OnRep_DoorState)
	FPDDoorReplicatedState DoorState;

	/** 에디터에 놓인 경첩 회전이다. 닫힌 자세의 기준이다. */
	FQuat ClosedHingeRotation = FQuat::Identity;

	/** 이 머신에서 재생 중인 경첩 회전량이다. 덜컹거림은 포함하지 않는다. */
	float CurrentYaw = 0.0f;
	float MotionStartYaw = 0.0f;
	float MotionTargetYaw = 0.0f;
	float MotionDuration = 0.0f;
	float MotionElapsed = 0.0f;
	bool bMoving = false;

	float RattleElapsed = 0.0f;
	float RattleSide = 0.0f;
	bool bRattling = false;
};
