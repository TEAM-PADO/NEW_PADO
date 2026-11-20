#pragma once

#include "Camera/CameraModifier.h"
#include "Components/ActorComponent.h"
#include "PDCameraFreelookComponent.generated.h"

class AController;
class APawn;
class APlayerCameraManager;
class UPDCameraFreelookComponent;

UCLASS()
class UPDCameraFreelookRotationModifier final : public UCameraModifier
{
	GENERATED_BODY()

public:
	virtual bool ProcessViewRotation(AActor* ViewTarget, float DeltaTime, FRotator& ViewRotation, FRotator& DeltaRotation) override;

	TWeakObjectPtr<UPDCameraFreelookComponent> Freelook;
};

/** Adds camera-facing rotation and hold-Alt free look to the player copy. */
UCLASS(meta = (BlueprintSpawnableComponent))
class UPDCameraFreelookComponent : public UActorComponent
{
	GENERATED_BODY()

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;

private:
	friend class UPDCameraFreelookRotationModifier;

	UFUNCTION()
	void OnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	void SetCameraManager(AController* Controller);
	void ProcessViewRotation(AActor* ViewTarget, FRotator& DeltaRotation);
	void EndFreelook();
	void RestoreMovementRotation();

	FRotator FreelookRotation = FRotator::ZeroRotator;
	bool bFreelooking = false;
	FRotator SavedBoomRotation = FRotator::ZeroRotator;
	bool bSavedAbsoluteRotation = false;
	bool bSavedUseControlRotation = false;
	bool bOverridingMovementRotation = false;
	TWeakObjectPtr<APlayerCameraManager> CameraManager;
	TWeakObjectPtr<UPDCameraFreelookRotationModifier> Modifier;
};
