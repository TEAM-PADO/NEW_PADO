#include "Tutorial/PDTutorialSequenceCue.h"

#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Tutorial/PDTutorialSubsystem.h"
#include "UI/PDUILog.h"

APDTutorialSequenceCue::APDTutorialSequenceCue()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void APDTutorialSequenceCue::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ULevelSequencePlayer* Player = Sequence ? Sequence->GetSequencePlayer() : nullptr;
	const bool bPlaying = Player && Player->IsPlaying();
	if (bPlaying && !bWasPlaying) FiredCues.Reset();
	bWasPlaying = bPlaying;
	if (!bPlaying) return;

	// 표시 프레임(Sequencer에 보이는 번호)으로 비교한다.
	const int32 Frame = Player->GetCurrentTime().Time.FrameNumber.Value;
	for (int32 Index = 0; Index < Cues.Num(); ++Index)
	{
		const FPDTutorialSequenceCueEntry& Cue = Cues[Index];
		if (FiredCues.Contains(Index) || Frame < Cue.Frame) continue;
		FiredCues.Add(Index);
		UE_LOG(LogPDUI, Log, TEXT("PD.Tutorial: sequence cue at frame %d (now %d)%s %d line(s)."), Cue.Frame, Frame,
			Cue.bCutRadio ? TEXT(" radio cut,") : TEXT(""), Cue.LineIds.Num());
		if (Cue.bCutRadio) UPDTutorialSubsystem::CutTutorialRadio(this);
		if (!Cue.LineIds.IsEmpty()) UPDTutorialSubsystem::PlayTutorialLines(this, Cue.LineIds);
	}
}
