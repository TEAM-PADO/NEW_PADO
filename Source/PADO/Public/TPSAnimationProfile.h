#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "TPSAnimationProfile.generated.h"

class UAnimInstance;
class UAnimMontage;
class UBlendSpace;

/** An authored animation action. Gameplay approval belongs to the combat system. */
USTRUCT(BlueprintType)
struct PADO_API FTPSMontageDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> Montage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (ClampMin = "0.01", UIMin = "0.01"))
	float PlayRate = 1.0f;

	/** Suppress aiming/weapon IK during this action. The montage authors its actual slot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	bool bFullBody = false;
};

/** Asset references only: no weapon implementation or sample content paths are required. */
UCLASS(BlueprintType)
class PADO_API UTPSAnimationProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Optional linked layer class. The receiving AnimBP must implement matching layer interfaces. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TPS|Animation")
	TSubclassOf<UAnimInstance> WeaponAnimationLayer;

	/** Optional aim-offset asset consumed by the receiving AnimGraph. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TPS|Animation")
	TObjectPtr<UBlendSpace> AimOffset = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TPS|Animation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AimWeight = 1.0f;

	/** Multiply by animation curves in the graph to release the support hand during reloads. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TPS|Animation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LeftHandIKWeight = 1.0f;

	/** Stable action names, such as Fire or Reload, mapped to project-authored montages. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TPS|Animation")
	TMap<FName, FTPSMontageDefinition> Actions;
};
