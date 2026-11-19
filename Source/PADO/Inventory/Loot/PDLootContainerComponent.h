#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PDLootContainerComponent.generated.h"

class APlayerState;
class UPDItemCatalog;
class UPDLootTable;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDLootContainerChangedSignature);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FPDLootItemRevealedSignature,
	APlayerState*, Viewer,
	const FPDItemInstance&, Item,
	bool, bHighlight);

/** 플레이어 한 명이 이 컨테이너에서 정체를 확인한 아이템과 지금 확인 중인 아이템이다. */
USTRUCT()
struct FPDLootRevealRecord
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<APlayerState> Viewer;

	/** 정체를 확인한 아이템 ID다. 칸이 아니라 아이템을 따라가므로 옮겨도 그대로다. */
	UPROPERTY()
	TArray<FGuid> Revealed;

	/** 지금 확인 중인 아이템이다. 없으면 무효다. */
	UPROPERTY()
	FGuid Revealing;

	/** Revealing의 확인이 끝나는 서버 시각이다. */
	UPROPERTY()
	float RevealEndServerTime = 0.0f;
};

/** 내용, 플레이어별 확인 상태, Revision을 한 복제 단위로 보낸다. */
USTRUCT()
struct FPDLootContainerReplicatedState
{
	GENERATED_BODY()

	UPROPERTY()
	FPDItemContainer Container;

	UPROPERTY()
	TArray<FPDLootRevealRecord> Reveals;

	/** 서버가 내용이나 확인 상태를 바꿀 때마다 1씩 늘린다. */
	UPROPERTY()
	int32 Revision = 0;
};

/**
 * 상자·시체처럼 여러 플레이어가 함께 쓰는 아이템 보관함이다. 어느 액터에든 붙는다.
 *
 * 내용은 서버만 바꾸고 모두에게 복제한다. 플레이어는 연 동안에만(열람 세션) 꺼내고 넣을 수 있고,
 * 요청은 명령 컴포넌트가 기대값과 함께 보낸다. 먼저 도착한 요청이 가져가고 늦은 요청은 Stale이다.
 *
 * 아이템 정체는 플레이어마다 따로 확인한다. 연 동안 칸 순서대로 아이템 하나씩 RevealSecondsPerItem
 * 동안 확인하고, 닫으면 멈췄다가 다시 열면 이어서 한다. 확인하기 전에는 꺼낼 수 없다. 자기가 넣은
 * 아이템은 바로 안다. 빈 칸은 확인하지 않는다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDLootContainerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDLootContainerComponent();

	virtual void InitializeComponent() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 서버에서 바뀌었을 때와 클라이언트가 새 내용을 받았을 때 알린다. */
	UPROPERTY(BlueprintAssignable, Category = "PD|Loot")
	FPDLootContainerChangedSignature OnContainerChanged;

	/** 서버에서, 플레이어 한 명이 아이템 하나의 정체를 확인했을 때 알린다. 좋은 아이템이면 bHighlight다. */
	UPROPERTY(BlueprintAssignable, Category = "PD|Loot")
	FPDLootItemRevealedSignature OnItemRevealed;

	// ── 조회 ────────────────────────────────────────────────────

	const FPDItemContainer& GetContainer() const { return State.Container; }

	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	TArray<FPDItemContainerEntry> GetEntries() const { return State.Container.GetEntries(); }

	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	int32 GetRevision() const { return State.Revision; }

	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	FText GetDisplayName() const { return DisplayName; }

	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	float GetRevealSecondsPerItem() const { return RevealSecondsPerItem; }

	/** 이 플레이어가 이 아이템의 정체를 알고 있는가. */
	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	bool IsRevealedFor(const APlayerState* Viewer, const FGuid& InstanceId) const;

	/** 이 플레이어가 지금 확인 중인 아이템과 남은 시간이다. 확인 중이 아니면 false다. */
	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	bool GetRevealProgress(const APlayerState* Viewer, FGuid& OutInstanceId, float& OutRemaining) const;

	/** 서버에서, 지금 이 플레이어가 열어 보고 있는가. */
	bool IsViewedBy(const APlayerState* Viewer) const;

	// ── 서버 API ───────────────────────────────────────────────

	/** 묶음 전체를 담는다. 못 담으면 아무것도 바꾸지 않는다. */
	EPDItemContainerResult ServerAddItem(const FPDItemInstance& Item);

	/** 새 ID로 아이템을 만들어 담는다. 시험·보급용이다. */
	EPDItemContainerResult ServerCreateItem(FGameplayTag ItemId, int32 Quantity);

	/**
	 * 루트 테이블을 굴려 담는다. 다 담지 못한 아이템은 버리고 경고를 남긴다(테이블이 칸보다 많이
	 * 내는 저작 실수다). 담은 아이템 수를 돌려준다.
	 */
	int32 ServerRollLoot(FRandomStream& Random);

	/** 플레이어가 열었다. 정체 확인을 시작하거나 이어서 한다. */
	void ServerBeginViewing(APlayerState* Viewer);

	/** 플레이어가 닫았다. 확인 중이던 아이템은 다음에 처음부터 다시 확인한다. */
	void ServerEndViewing(APlayerState* Viewer);

	/** Bulk reveal for authored/debug setup. Deposits must use instance IDs instead. */
	void ServerRevealItemKindFor(APlayerState* Viewer, FGameplayTag ItemId);
	void ServerRevealItemsFor(APlayerState* Viewer, const TArray<FGuid>& InstanceIds);

	/** Never merge deposited items into a stack the depositor has not investigated. */
	EPDItemContainerResult PlanKnownInsertion(FPDItemContainer& Plan, const FPDItemInstance& Item,
		int32 TargetSlot, const UPDItemCatalog& Catalog, const APlayerState* Viewer, TArray<FGuid>& OutKnownIds) const;

	/** 바뀐 내용을 반영한다. 플레이어 명령은 인벤토리 컴포넌트가 두 쪽을 함께 검사한 뒤 부른다. */
	void ServerCommitContainer(FPDItemContainer&& NewContainer);

	/** 굴리기 전에 루트 테이블을 바꾼다. 한 클래스로 여러 종류의 적을 만들 때 스폰 직후 서버에서 부른다. */
	void SetLootTable(UPDLootTable* InLootTable) { LootTable = InLootTable; }

	/** 파생 액터가 기본 컨테이너의 동작과 표시를 설정한다. 게임 시작 전에 호출한다. */
	void SetSlotCapacity(int32 Capacity) { SlotCapacity = FMath::Max(Capacity, 0); }
	void SetRollLootAtBeginPlay(bool bEnabled) { bRollLootAtBeginPlay = bEnabled; }
	void SetRevealSecondsPerItem(float Seconds) { RevealSecondsPerItem = FMath::Max(Seconds, 0.0f); }
	void SetDisplayName(const FText& InDisplayName) { DisplayName = InDisplayName; }

	void SetCatalogOverride(UPDItemCatalog* InCatalog) { CatalogOverride = InCatalog; }
	const UPDItemCatalog* GetCatalog() const;

	/** 서버가 가림을 볼 때 겨누는 지점이다. 기본은 주인 액터 위치다. */
	virtual FVector GetAccessLocation() const;

protected:
	/** 서버(리슨 호스트 포함)에서만 true다. */
	bool HasServerAuthority() const;

	/** 시작할 때 루트 테이블을 굴리는가. 시체처럼 나중에 채우는 컨테이너는 끈다. */
	bool bRollLootAtBeginPlay = true;

	/** 칸 수다. 0이면 제한 없음. 무게 제한은 없다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot", meta = (ClampMin = "0"))
	int32 SlotCapacity = 12;

	/** 화면의 외부 컬럼 제목이다("상자", "시체" 등). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot")
	FText DisplayName;

	/** 아이템 하나의 정체를 확인하는 시간(초)이다. 기획 기준은 1초다. 0이면 바로 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot", meta = (ClampMin = "0.0", Units = "s"))
	float RevealSecondsPerItem = 1.0f;

	/** 시작할 때 굴릴 루트 테이블이다. 비우면 굴리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot")
	TObjectPtr<UPDLootTable> LootTable;

private:
	UPROPERTY(ReplicatedUsing = OnRep_State)
	FPDLootContainerReplicatedState State;

	UPROPERTY(Transient)
	TObjectPtr<UPDItemCatalog> CatalogOverride;

	/** 서버에서 지금 열어 보고 있는 플레이어다. 복제하지 않는다. */
	TArray<TWeakObjectPtr<APlayerState>> Viewers;

	FTimerHandle RevealTimerHandle;

	UFUNCTION()
	void OnRep_State();

	float GetServerTime() const;
	FPDLootRevealRecord* FindRecord(const APlayerState* Viewer);
	const FPDLootRevealRecord* FindRecord(const APlayerState* Viewer) const;
	FPDLootRevealRecord& FindOrAddRecord(APlayerState* Viewer);

	/** 확인 중인 아이템이 끝났으면 확정하고, 다음 아이템을 고른다. 바뀐 것이 있으면 true다. */
	bool AdvanceReveal(FPDLootRevealRecord& Record);
	void HandleRevealTimer();
	void UpdateRevealTimer();

	/** 없어진 아이템의 확인 기록을 지운다. */
	void PruneReveals();
	void MarkChanged();
};
