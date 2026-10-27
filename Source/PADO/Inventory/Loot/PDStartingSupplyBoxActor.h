#pragma once

#include "CoreMinimal.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "PDStartingSupplyBoxActor.generated.h"

class APDRaidGameState;
class UPDStartingSupplyDefinition;

/** 출발지 보급은 랜덤 굴림·순차 검색 없이 즉시 확인한다. */
UCLASS()
class PADO_API UPDStartingSupplyContainerComponent : public UPDLootContainerComponent
{
	GENERATED_BODY()
public:
	UPDStartingSupplyContainerComponent();
};

/** 시작점에 한 개 배치하는 공용 상자. 실제 레이드 시작 확정 이벤트에 한 번만 채운다. */
UCLASS(Blueprintable)
class PADO_API APDStartingSupplyBoxActor : public APDLootBoxActor
{
	GENERATED_BODY()

public:
	APDStartingSupplyBoxActor(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Supply")
	TObjectPtr<UPDStartingSupplyDefinition> SupplyDefinition;

	/** 서버의 레이드 시작 처리/시험 진입점. 재호출·다른 ID로 호출해도 같은 상자를 재충전하지 않는다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Supply")
	bool InitializeForRaid(const FGuid& RaidId, int32 StartingPlayerCount);

	UFUNCTION(BlueprintPure, Category = "PD|Supply")
	int32 GetInitializedPlayerCount() const { return InitializedPlayerCount; }

	UFUNCTION(BlueprintPure, Category = "PD|Supply")
	FGuid GetInitializedRaidId() const { return InitializedRaidId; }

#if WITH_EDITORONLY_DATA
	/** 레이드 GameState가 없는 PIE 테스트 맵 전용. 실제 게임에서는 무시한다. */
	UPROPERTY(EditInstanceOnly, Category = "PD|Supply|Preview", meta = (ClampMin = "0", ClampMax = "4"))
	int32 PreviewPlayerCount = 0;
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(Replicated)
	int32 InitializedPlayerCount = 0;

	UPROPERTY(Replicated)
	FGuid InitializedRaidId;

	TWeakObjectPtr<APDRaidGameState> BoundRaidState;
	void HandleRaidStarted(const FGuid& RaidId, int32 StartingPlayerCount);
};
