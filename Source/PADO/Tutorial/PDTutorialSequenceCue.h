#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDTutorialSequenceCue.generated.h"

class ALevelSequenceActor;

/** 시퀀스의 한 프레임에서 일어날 튜토리얼 연출이다. */
USTRUCT(BlueprintType)
struct PADO_API FPDTutorialSequenceCueEntry
{
	GENERATED_BODY()

	/** 시퀀스 표시 프레임(Sequencer에 보이는 번호, 예: 30fps의 0070)이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial", meta = (ClampMin = "0"))
	int32 Frame = 0;

	/** 무전을 끊는다(음성·자막·키 안내를 바로 내림). 대사보다 먼저 처리한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	bool bCutRadio = false;

	/** 띄울 대사 id(DT_TutorialLines 행 이름)다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TArray<FName> LineIds;
};

/**
 * 레벨 시퀀스가 재생되는 동안 정한 프레임에 튜토리얼 대사를 띄우거나 무전을 끊는다.
 * 시퀀스 디렉터 BP나 트리거 BP를 고치지 않고 레벨에 놓은 이 액터의 목록만 바꾸면 된다.
 */
UCLASS()
class PADO_API APDTutorialSequenceCue : public AActor
{
	GENERATED_BODY()

public:
	APDTutorialSequenceCue();
	virtual void Tick(float DeltaSeconds) override;

	/** 지켜볼 레벨 시퀀스 액터다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TObjectPtr<ALevelSequenceActor> Sequence;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TArray<FPDTutorialSequenceCueEntry> Cues;

private:
	TSet<int32> FiredCues;
	bool bWasPlaying = false;
};
