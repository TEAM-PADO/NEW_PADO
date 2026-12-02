#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Tutorial/Struct/PDTutorialLine.h"
#include "PDTutorialLineTrigger.generated.h"

class UBoxComponent;
class UDataTable;

/**
 * 튜토리얼 무전 한 구간이다. 로컬 플레이어가 상자에 처음 들어오면 대사를 튜토리얼 HUD에 넘기고,
 * 같은 자리에 있던 월드 안내 텍스트(TextRenderActor 등)를 숨긴다. 한 번만 동작한다.
 */
UCLASS()
class PADO_API APDTutorialLineTrigger : public AActor
{
	GENERATED_BODY()

public:
	APDTutorialLineTrigger();

	/** 차례로 재생할 대사 id(대사 표의 행 이름)다. 줄 사이 간격은 각 행의 Delay가 정한다(예: T10a → T10b). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TArray<FName> LineIds;

	/** 비우면 UPDUISettings::TutorialLineTable을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial", meta = (RequiredAssetDataTags = "RowStructure=/Script/PADO.PDTutorialLine"))
	TSoftObjectPtr<UDataTable> LineTableOverride;

	/** 이 구간이 시작되면 숨길 월드 안내 액터다. 지우지 않고 게임 중에만 숨긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TArray<TSoftObjectPtr<AActor>> ActorsToHide;

	/** true면 게임 시작 때 ActorsToHide를 바로 숨긴다. 자막·음성이 월드 텍스트를 완전히 대신할 때 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tutorial")
	bool bHideActorsOnBeginPlay = false;

	UFUNCTION(BlueprintPure, Category = "PADO|Tutorial")
	bool HasTriggered() const { return bTriggered; }

	/** 겹침 없이 바로 이 구간을 재생한다. 테스트와 연출 BP에서 쓴다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Tutorial")
	bool TriggerFor(APawn* Pawn);

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tutorial")
	TObjectPtr<UBoxComponent> Trigger;

private:
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	void HideActors();

	bool bTriggered = false;
};
