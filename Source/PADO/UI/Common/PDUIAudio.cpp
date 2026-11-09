#include "UI/Common/PDUIAudio.h"
#include "Engine/World.h"

#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UI/PDUISettings.h"

USoundBase* PDUIAudio::GetSound(const EPDUIFeedbackSound Cue)
{
	const auto* Sound = GetDefault<UPDUISettings>()->FeedbackSounds.Find(Cue);
	return Sound ? Sound->LoadSynchronous() : nullptr;
}

void PDUIAudio::Play(const UObject* Context, const EPDUIFeedbackSound Cue, const float Pitch)
{
	if (!Context || !Context->GetWorld() || Context->GetWorld()->GetNetMode() == NM_DedicatedServer) return;
	if (USoundBase* Sound = GetSound(Cue))
	{
		UGameplayStatics::PlaySound2D(Context, Sound, 1.f, Pitch, 0.f, nullptr, nullptr, true);
	}
}

UAudioComponent* PDUIAudio::Spawn(const UObject* Context, const EPDUIFeedbackSound Cue, const bool bPersistAcrossTravel)
{
	if (!Context || !Context->GetWorld() || Context->GetWorld()->GetNetMode() == NM_DedicatedServer) return nullptr;
	if (USoundBase* Sound = GetSound(Cue))
	{
		return UGameplayStatics::SpawnSound2D(Context, Sound, 1.f, 1.f, 0.f, nullptr, bPersistAcrossTravel);
	}
	return nullptr;
}
