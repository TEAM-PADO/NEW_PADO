#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DeveloperSettings.h"
#include "Core/Raid/Struct/PDLootCountRange.h"
#include "PDLootPlacementComponent.generated.h"

class APDLootBoxActor;
class APDRaidGameState;
class UPDRaidLootDefinition;

USTRUCT(BlueprintType)
struct FPDLootMapRule
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "내용물")
	TSoftObjectPtr<UWorld> Map;
	UPROPERTY(EditAnywhere, Category = "내용물")
	TSoftObjectPtr<UPDRaidLootDefinition> LootDefinition;
};

/** @brief 건물 종류별 시험용 배치 수와 상자 클래스를 지정합니다. */
USTRUCT(BlueprintType)
struct FPDLootBuildingRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "상자 배치")
	TSoftClassPtr<AActor> BuildingClass;

	/** @brief 배열 0~3은 시작 인원 1~4명입니다. 정확히 네 범위를 설정합니다. */
	UPROPERTY(EditAnywhere, Category = "상자 배치", meta = (TitleProperty = "{MinBoxCount} ~ {MaxBoxCount}"))
	TArray<FPDLootCountRange> PlayerCountRanges;

	/** @brief 잘못된 범위는 기본값으로 대체하지 않고 거절합니다. */
	bool TryGetCountRange(int32 StartingPlayerCount, FPDLootCountRange& OutRange) const;

	/** @brief 후보의 크기와 피벗에 맞는 상자만 지정합니다. */
	UPROPERTY(EditAnywhere, Category = "상자 배치")
	TSoftClassPtr<APDLootBoxActor> BoxClass;
};

/** @brief 건물 후보 추첨과 맵별 구역 내용물 총량 설정입니다. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO Loot Placement"))
class PADO_API UPDLootPlacementSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** @brief 동일 건물 클래스는 한 번만 등록합니다. */
	UPROPERTY(EditAnywhere, Config, Category = "상자 배치")
	TArray<FPDLootBuildingRule> BuildingRules;
	UPROPERTY(EditAnywhere, Config, Category = "내용물")
	TArray<FPDLootMapRule> MapLoot;
};

/** @brief 서버에서 시작 확정된 레이드마다 건물 후보를 추첨합니다. */
UCLASS(ClassGroup = (PADO))
class PADO_API UPDLootPlacementComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UPDLootPlacementComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class FPDLootPlacementTest;
	/** @brief 서버의 시작 이벤트 및 늦은 구독 시 같은 처리를 실행합니다. */
	void HandleRaidStarted(const FGuid& RaidId, int32 StartingPlayerCount);

	TWeakObjectPtr<APDRaidGameState> BoundState;
	FDelegateHandle StartedHandle;
	/** @brief 동일 출격 이벤트의 중복 생성을 막습니다. */
	FGuid ProcessedRaidId;
};
