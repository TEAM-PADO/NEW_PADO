#pragma once

#include "CoreMinimal.h"
#include "Character/Enum/PDLifeState.h"
#include "Engine/NetSerialization.h"
#include "PDRaidMapPosition.generated.h"

class APlayerState;
class APDCharacterBase;

/** A raid member's world position, available even when their pawn is outside network relevancy. */
USTRUCT()
struct FPDRaidMapPosition
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<APlayerState> PlayerState = nullptr;

	UPROPERTY()
	FVector_NetQuantize Location = FVector::ZeroVector;

	UPROPERTY()
	EPDLifeState LifeState = EPDLifeState::Alive;

	/** The corpse can still be relevant after the original pawn is unpossessed. */
	UPROPERTY()
	TObjectPtr<APDCharacterBase> Corpse = nullptr;
};
