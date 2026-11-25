#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "PDRaidQuestGate.generated.h"

class UBoxComponent;
class USceneComponent;
class UInstancedStaticMeshComponent;

UENUM(BlueprintType)
enum class EPDRaidQuestGatePhase : uint8
{
	Closed,
	Opening,
	Open
};

USTRUCT(BlueprintType)
struct FPDRaidQuestGateState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Raid Gate")
	EPDRaidQuestGatePhase Phase = EPDRaidQuestGatePhase::Closed;

	UPROPERTY(BlueprintReadOnly, Category = "Raid Gate")
	double StartServerTime = 0.0;
};

/** Both cave entrances share one authoritative gate state. */
UCLASS(Blueprintable)
class PADO_API APDRaidQuestGate : public AActor
{
	GENERATED_BODY()

public:
	APDRaidQuestGate();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Attach the closed rock dressing below these anchors. Keep open-state dressing separate. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Raid Gate")
	TObjectPtr<USceneComponent> FirstEntrance;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Raid Gate")
	TObjectPtr<USceneComponent> SecondEntrance;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Raid Gate")
	TObjectPtr<UBoxComponent> FirstBlocker;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Raid Gate")
	TObjectPtr<UBoxComponent> SecondBlocker;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Raid Gate")
	TObjectPtr<UInstancedStaticMeshComponent> FirstRockWall;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Raid Gate")
	TObjectPtr<UInstancedStaticMeshComponent> SecondRockWall;

	UPROPERTY(EditAnywhere, Category = "Raid Gate")
	FName RequiredQuestId;

	/** Time between the opening sequence starting and both entrances becoming passable. */
	UPROPERTY(EditAnywhere, Category = "Raid Gate", meta = (ClampMin = "0"))
	float OpenDelay = 0.0f;

	/** Use the server timestamp to seek the local sequence if replication arrives late. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Raid Gate")
	void OnGateStateChanged(const FPDRaidQuestGateState& NewState);

private:
	void EvaluateParty(const FGuid& RaidId, int32 StartingPlayerCount);
	void FinishOpening();

	UFUNCTION()
	void ApplyGateState();

	UPROPERTY(ReplicatedUsing = ApplyGateState)
	FPDRaidQuestGateState GateState;

	FTimerHandle OpeningTimer;
	bool bEvaluatedAtRaidStart = false;
};
