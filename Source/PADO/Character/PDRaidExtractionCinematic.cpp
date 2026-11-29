#include "Character/PDPlayerController.h"

#include "Core/Raid/PDRaidGameState.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "InputKeyEventArgs.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "PADO.h"
#include "TimerManager.h"
#include "Tracks/MovieSceneLevelVisibilityTrack.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "UI/PDUISubsystem.h"

namespace
{
	ULevelSequence* CreateCarcassExtractionSequence()
	{
		static const TSoftObjectPtr<ULevelSequence> SourceSequence(FSoftObjectPath(
			TEXT("/Game/PADO/JGE/Carcass/Cinematics/LS_Carcass_TNT_Opening.LS_Carcass_TNT_Opening")));
		const ULevelSequence* Source = SourceSequence.LoadSynchronous();
		if (!Source || !Source->GetMovieScene() || !Source->GetMovieScene()->GetCameraCutTrack())
		{
			return nullptr;
		}

		ULevelSequence* Sequence = DuplicateObject(Source, GetTransientPackage());
		Sequence->SetFlags(RF_Transient);
		UMovieScene& Scene = *Sequence->GetMovieScene();
		TArray<UMovieSceneTrack*> WorldStateTracks;
		// The authored preview hides the raid's gameplay sublevel and disables the quest gate.
		// Keep both under raid authority even when the listen host is the player watching.
		for (UMovieSceneTrack* Track : Scene.GetTracks())
		{
			if (Track && Track->IsA<UMovieSceneLevelVisibilityTrack>())
			{
				WorldStateTracks.Add(Track);
			}
		}
		static const FName GateCollisionProperty(TEXT("bActorEnableCollision"));
		for (const FMovieSceneBinding& Binding : AsConst(Scene).GetBindings())
		{
			for (UMovieSceneTrack* Track : Binding.GetTracks())
			{
				const UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track);
				if (PropertyTrack && PropertyTrack->GetPropertyName() == GateCollisionProperty)
				{
					WorldStateTracks.Add(Track);
				}
			}
		}
		for (UMovieSceneTrack* Track : WorldStateTracks)
		{
			Scene.RemoveTrack(*Track);
		}
		return Sequence;
	}
}

bool APDPlayerController::TryPlayRaidExtractionCinematic(bool bPartyResolved)
{
	UWorld* World = GetWorld();
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!World || !World->GetGameState<APDRaidGameState>() || !LocalPlayer || !PlayerCameraManager)
	{
		return false;
	}

	FMovieSceneSequencePlaybackSettings Settings;
	Settings.FinishCompletionStateOverride = EMovieSceneCompletionModeOverride::ForceRestoreState;
	ALevelSequenceActor* Actor = nullptr;
	ULevelSequencePlayer* SequencePlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(this, CreateCarcassExtractionSequence(), Settings, Actor);
	if (!SequencePlayer || !Actor || SequencePlayer->GetDuration().AsSeconds() <= 0.0)
	{
		if (Actor) Actor->Destroy();
		UE_LOG(LogPDSession, Warning, TEXT("Carcass extraction cinematic unavailable. Showing raid result."));
		return false;
	}

	RaidExtractionSequence = Actor;
	bRaidCinematicPartyResolved = bPartyResolved;
	SequencePlayer->OnFinished.AddDynamic(this, &ThisClass::FinishRaidExtractionCinematic);
	// An interrupted sequence must still release the existing result confirmation and return flow.
	const float Timeout = static_cast<float>(SequencePlayer->GetDuration().AsSeconds() + 1.0);
	GetWorldTimerManager().SetTimer(RaidExtractionCinematicTimeout, this, &ThisClass::FinishRaidExtractionCinematic, Timeout, false);
	if (UPDUISubsystem* UI = LocalPlayer->GetSubsystem<UPDUISubsystem>())
	{
		UI->SetRaidCinematicActive(true);
	}
	UE_LOG(LogPDSession, Display, TEXT("Carcass extraction cinematic started."));
	SequencePlayer->Play();
	return true;
}

void APDPlayerController::FinishRaidExtractionCinematic()
{
	const bool bPartyResolved = bRaidCinematicPartyResolved;
	const auto DeferredTarget = RaidCinematicSpectatorTarget;
	ClearRaidExtractionCinematic();
	if (DeferredTarget.IsSet())
	{
		Super::ClientSetViewTarget_Implementation(DeferredTarget->Get(), {});
	}
	UE_LOG(LogPDSession, Display, TEXT("Carcass extraction cinematic ended. Showing raid result."));
	ShowRaidResult(true, bPartyResolved);
}

void APDPlayerController::ClearRaidExtractionCinematic()
{
	if (!IsPlayingRaidExtractionCinematic())
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(RaidExtractionCinematicTimeout);
	RaidCinematicSpectatorTarget.Reset();
	if (ALevelSequenceActor* Actor = RaidExtractionSequence.Get())
	{
		if (ULevelSequencePlayer* SequencePlayer = Actor->GetSequencePlayer())
		{
			SequencePlayer->OnFinished.RemoveDynamic(this, &ThisClass::FinishRaidExtractionCinematic);
			SequencePlayer->Stop();
		}
		Actor->Destroy();
	}
	RaidExtractionSequence.Reset();
	if (ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UPDUISubsystem* UI = LocalPlayer->GetSubsystem<UPDUISubsystem>())
		{
			UI->SetRaidCinematicActive(false);
		}
	}
}

bool APDPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	return (IsPlayingRaidExtractionCinematic() && Params.Event != IE_Released) || Super::InputKey(Params);
}

void APDPlayerController::PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel)
{
	ClearRaidExtractionCinematic();
	Super::PreClientTravel(PendingURL, TravelType, bIsSeamlessTravel);
}

void APDPlayerController::ClientSetViewTarget_Implementation(AActor* Target, FViewTargetTransitionParams TransitionParams)
{
	if (IsPlayingRaidExtractionCinematic())
	{
		// Sequencer restores the previous view. Retain a party camera change received during playback.
		RaidCinematicSpectatorTarget.Emplace(Target);
		return;
	}
	Super::ClientSetViewTarget_Implementation(Target, TransitionParams);
}
