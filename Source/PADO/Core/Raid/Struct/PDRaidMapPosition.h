#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "PDRaidMapPosition.generated.h"

class APlayerState;

/** A raid member's world position, available even when their pawn is outside network relevancy. */
USTRUCT()
struct FPDRaidMapPosition
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<APlayerState> PlayerState = nullptr;

	UPROPERTY()
	FVector_NetQuantize Location = FVector::ZeroVector;
};
