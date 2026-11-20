#pragma once

#include "Components/ActorComponent.h"
#include "PDPointFireTestComponent.generated.h"

class AController;
class APawn;
class APDPlayerController;
class APDWorldItemActor;
class ATPSCharacterBase;
class UEnhancedInputComponent;
class UInputAction;

/** The walk-to-point-fire experiment. Add to the placed test pawn only. */
UCLASS(meta = (BlueprintSpawnableComponent))
class UPDPointFireTestComponent final : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDPointFireTestComponent();

	UFUNCTION(BlueprintPure, Category = "Point Fire")
	bool IsPointFireRaised() const;

	UFUNCTION(BlueprintPure, Category = "Point Fire")
	bool CanFireFromPointFire() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
	enum class EPhase : uint8 { Inactive, Raising, Firing, Lowering };

	UPROPERTY(EditAnywhere, Category = "Point Fire")
	TObjectPtr<UInputAction> AttackAction;

	UPROPERTY(EditAnywhere, Category = "Point Fire")
	TObjectPtr<UInputAction> WalkAction;

	UPROPERTY(EditAnywhere, Category = "Point Fire", meta = (ClampMin = "0.0", Units = "s"))
	float RaiseSeconds = 0.22f;

	UPROPERTY(EditAnywhere, Category = "Point Fire", meta = (ClampMin = "0.0", Units = "s"))
	float LowerSeconds = 0.12f;

	UPROPERTY(Transient)
	TObjectPtr<UEnhancedInputComponent> LocalInput;

	UFUNCTION()
	void OnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	void BindController(APDPlayerController* NewController);
	void PressAttack();
	void ReleaseAttack();
	void CancelAttack();
	void EndPointFire();
	bool IsManualWalkRequested() const;
	bool CanKeepPointFire() const;
	bool IsWithinFiringSpeedAndFacing() const;

	TWeakObjectPtr<APDPlayerController> Controller;
	TWeakObjectPtr<APDWorldItemActor> Weapon;
	EPhase Phase = EPhase::Inactive;
	float PhaseTime = 0.0f;
	bool bTriggerHeld = false;
	bool bWalkBeforePointFire = false;
};
