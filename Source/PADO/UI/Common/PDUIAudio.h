#pragma once

#include "CoreMinimal.h"

enum class EPDUIFeedbackSound : uint8;
class USoundBase;
class UAudioComponent;

namespace PDUIAudio
{
	USoundBase* GetSound(EPDUIFeedbackSound Cue);
	void Play(const UObject* Context, EPDUIFeedbackSound Cue, float Pitch = 1.f);
	UAudioComponent* Spawn(const UObject* Context, EPDUIFeedbackSound Cue, bool bPersistAcrossTravel = false);
}
