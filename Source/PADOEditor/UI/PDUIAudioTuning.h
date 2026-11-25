#pragma once
#include "CoreMinimal.h"
class USoundWave;
class UWorld;
class SWidget;
class UAudioComponent;

/** Editor-only UI sound authoring. Playback continues to use the existing sound assets/classes. */
namespace PDUIAudioTuning
{
	void Register();
	void Unregister();
	void Open();
	TSharedRef<SWidget> CreatePanel();
	TArray<USoundWave*> CollectWaves();
	/** No transactions or saves: callers own the editing transaction. Returns false for invalid input. */
	bool SetLevels(USoundWave& Wave, float Volume, float Pitch);
	bool SaveWaves(const TArray<USoundWave*>& Waves);
	UAudioComponent* PlayPreview(USoundWave& Wave);
	UWorld* FindPreviewWorld();
}
