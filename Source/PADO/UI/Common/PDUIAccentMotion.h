#pragma once

#include "CoreMinimal.h"

class UUserWidget;
class FActiveTimerHandle;

/** Short, event-driven accents. Settled inventory tiles do not register a timer. */
struct FPDUIAccentMotion
{
	FName ImageName=TEXT("FX_Interaction");
	float Level = 0.f;
	float Target = 0.f;
	float Elapsed = .32f;
	TWeakPtr<FActiveTimerHandle> Timer;

	void SetTarget(UUserWidget& Owner, bool bFocused, bool bPulse);
	/** Item selection stays warm; hover/focus adds a separate travelling highlight. */
	void SetItemState(UUserWidget& Owner, bool bSelected, bool bAttention, bool bPulse);
	void Advance(UUserWidget& Owner, float DeltaSeconds);
	void Reset(UUserWidget& Owner);
};

namespace PDUIAccent
{
	/** The authored image/material owns geometry, tint and maximum strength. */
	void Paint(UUserWidget& Owner, FName ImageName, float Focus, float Pulse, float Phase);
}
