#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TPSAnimationTypes.h"
#include "TPSCharacterMovementComponent.generated.h"

class FSavedMove_TPSCharacter;

/** Character movement with predicted walk, sprint, and aim intent. */
UCLASS(ClassGroup = Movement, meta = (BlueprintSpawnableComponent))
class PADO_API UTPSCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UTPSCharacterMovementComponent();

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TPS|Movement", meta = (ClampMin = "0", Units = "cm/s"))
	float WalkingSpeed = 180.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TPS|Movement", meta = (ClampMin = "0", Units = "cm/s"))
	float RunningSpeed = 450.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TPS|Movement", meta = (ClampMin = "0", Units = "cm/s"))
	float SprintingSpeed = 650.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TPS|Movement", meta = (ClampMin = "0", Units = "cm/s"))
	float AimingSpeed = 250.f;

	/** Shouldered and aiming share this turn rate; free locomotion retains RotationRate.Yaw. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "TPS|Movement", meta = (ClampMin = "0", Units = "deg/s"))
	float AimingRotationRate = 1440.f;

	UFUNCTION(BlueprintCallable, Category = "TPS|Movement")
	void SetWantsToWalk(bool bNewWantsToWalk);

	UFUNCTION(BlueprintCallable, Category = "TPS|Movement")
	void SetWantsToSprint(bool bNewWantsToSprint);

	UFUNCTION(BlueprintCallable, Category = "TPS|Movement")
	void SetWantsToAim(bool bNewWantsToAim);

	UFUNCTION(BlueprintPure, Category = "TPS|Movement")
	bool IsWalkingRequested() const { return bWantsToWalk; }

	UFUNCTION(BlueprintPure, Category = "TPS|Movement")
	bool IsSprintingRequested() const { return bWantsToSprint; }

	UFUNCTION(BlueprintPure, Category = "TPS|Movement")
	bool IsAimingRequested() const { return bWantsToAim; }

	/** Effective sprint intent, independent of velocity; aim, walk and crouch suppress it. */
	UFUNCTION(BlueprintPure, Category = "TPS|Movement")
	bool IsSprinting() const;

	UFUNCTION(BlueprintPure, Category = "TPS|Movement")
	bool IsAiming() const { return bWantsToAim; }

	/**
	 * 애니메이션이 고를 걸음 상태. 앉기·조준·걷기 입력은 Walk다.
	 * 감속 효과로 느려지면 입력은 그대로 두고, 느려진 최고 속도가 가장 가까운
	 * 기본 속도(Walking·Running·SprintingSpeed)의 걸음 상태로 낮춘다.
	 */
	UFUNCTION(BlueprintPure, Category = "TPS|Movement")
	ETPSGait GetLocomotionGait() const;

	/**
	 * Speed effects applied by others, such as slow or haste, as a multiplier on every
	 * intent speed. 1 means unchanged. The server drives it through replicated state,
	 * so it is not part of the predicted move data.
	 */
	UFUNCTION(BlueprintCallable, Category = "TPS|Movement")
	void SetExternalSpeedScale(float NewScale);

	UFUNCTION(BlueprintPure, Category = "TPS|Movement")
	float GetExternalSpeedScale() const { return ExternalSpeedScale; }

	/**
	 * Like the external scale, but applied only while not aiming. The aim intent is
	 * predicted with the move, so this component decides when it applies.
	 */
	UFUNCTION(BlueprintCallable, Category = "TPS|Movement")
	void SetUnaimedSpeedScale(float NewScale);

	UFUNCTION(BlueprintPure, Category = "TPS|Movement")
	float GetUnaimedSpeedScale() const { return UnaimedSpeedScale; }

	virtual float GetMaxSpeed() const override;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual bool ClientUpdatePositionAfterServerUpdate() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

private:
	friend class FSavedMove_TPSCharacter;

	// Jump/crouch retain the engine's flags; these three bits travel with each saved move.
	static constexpr uint8 IntentMask = FSavedMove_Character::FLAG_Custom_0
		| FSavedMove_Character::FLAG_Custom_1 | FSavedMove_Character::FLAG_Custom_2;

	bool bWantsToWalk = false;
	bool bWantsToSprint = false;
	bool bWantsToAim = false;
	bool bUsingAimRotationRate = false;
	double NonAimingRotationRateYaw = 540.0;
	float ExternalSpeedScale = 1.f;
	float UnaimedSpeedScale = 1.f;

	/** Speed chosen by the predicted intents, before external effects. */
	float GetIntentSpeed() const;

	/** 입력 속도에 외부 감속과 비조준 감속을 곱한 값. 살아 있을 때 지상 최고 속도와 같다. */
	float GetScaledIntentSpeed() const;

	/** Owner predicts through saved moves; only simulated proxies receive this state. */
	UPROPERTY(ReplicatedUsing = OnRep_MovementIntent)
	uint8 ReplicatedMovementIntent = 0;

	UFUNCTION()
	void OnRep_MovementIntent();

	uint8 GetMovementIntent() const;
	void ApplyMovementIntent(uint8 NewIntent);
	void ApplyRotationPolicy();
	void PublishMovementIntent();
};
