#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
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
