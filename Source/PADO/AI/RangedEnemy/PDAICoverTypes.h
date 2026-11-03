#pragma once

#include "CoreMinimal.h"
#include "PDAICoverTypes.generated.h"

UENUM(BlueprintType)
enum class EPDAICoverPosture : uint8
{
	Standing,
	Crouching
};

USTRUCT(BlueprintType)
struct FPDAICoverSelection
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") FVector HideLocation = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") FVector FireLocation = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Cover") EPDAICoverPosture HidePosture = EPDAICoverPosture::Standing;
};
