#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "TPSAnimationTypes.h"
#include "TPSAnimInstance.generated.h"

class ACharacter;
class UTPSAnimationProfile;

/** Native input boundary for an asset-authored locomotion/weapon AnimGraph. */
UCLASS(Blueprintable, BlueprintType, Transient)
class PADO_API UTPSAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
    UPROPERTY(BlueprintReadOnly, Category="TPS|Animation")
    bool bTPSCharacterOwner = false;
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	/** This copy contains no actors, components, or other UObject references. */
	UFUNCTION(BlueprintPure, Category = "TPS|Animation", meta = (BlueprintThreadSafe))
	FTPSAnimationState GetTPSAnimationState() const { return TPSState; }

	/** Read the profile on the game thread; worker graphs use cached values/asset inputs. */
	UFUNCTION(BlueprintPure, Category = "TPS|Animation")
	UTPSAnimationProfile* GetTPSAnimationProfile() const { return TPSAnimationProfile; }

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	FTPSAnimationState TPSState;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	TObjectPtr<UTPSAnimationProfile> TPSAnimationProfile = nullptr;

	/** Cached profile weight, enabled while aiming and suppressed during full-body actions. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	float TPSAimWeight = 0.0f;

	/** Cached profile weight; the graph additionally applies its reload/hand-release curves. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "TPS|Animation")
	float TPSLeftHandIKWeight = 0.0f;

private:
	TWeakObjectPtr<ACharacter> PreviousCharacter;
	bool bHasPreviousState = false;
};
