#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"
#include "PDInventoryComponent.generated.h"

class APawn;
class UPDItemCatalog;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDInventoryChangedSignature);

/**
 * Drop 명령이 꺼낸 아이템을 바닥에 내려놓는다. 내려놓았으면 true다.
 * false면 인벤토리는 바뀌지 않는다.
 */
DECLARE_DELEGATE_RetVal_OneParam(bool, FPDInventoryDropHandler, const FPDItemInstance& /*DroppedItem*/);

/** 컨테이너와 Revision을 한 복제 단위로 보낸다. 둘이 따로 도착하지 않는다. */
USTRUCT()
struct FPDInventoryReplicatedState
{
	GENERATED_BODY()

	UPROPERTY()
	FPDItemContainer Container;

	/** 서버가 내용을 바꿀 때마다 1씩 늘린다. 요청 결과와 화면 반영 시점을 맞추는 데 쓴다. */
	UPROPERTY()
	int32 Revision = 0;
};

/**
 * 플레이어 개인 인벤토리다. `APDPlayerState`에 붙는다.
 *
 * 내용은 서버만 바꾸고 소유한 플레이어에게만 복제한다. 다른 플레이어는 내용을 받지 않는다.
 * 클라이언트는 `UPDInventoryCommandComponent`로 요청을 보내고, 서버가 검사해 반영한 결과를
 * 복제로 받는다. 줍기·사용·보상처럼 게임 규칙이 정하는 변경은 서버 API(Server*)로 한다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDInventoryComponent();

	virtual void InitializeComponent() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 이 몸을 조종하는 플레이어의 인벤토리다. PlayerState가 없으면(AI 등) null이다. */
	static UPDInventoryComponent* FindForPawn(const APawn* Pawn);

	/** 서버에서 바뀌었을 때와 클라이언트가 새 내용을 받았을 때 알린다. */
	UPROPERTY(BlueprintAssignable, Category = "PD|Inventory")
	FPDInventoryChangedSignature OnInventoryChanged;

	// ── 조회 (서버·소유 클라이언트) ─────────────────────────────

	const FPDItemContainer& GetContainer() const { return State.Container; }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	TArray<FPDItemContainerEntry> GetEntries() const { return State.Container.GetEntries(); }

	/** 빈 슬롯이면 false다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	bool GetItemAtSlot(int32 SlotIndex, FPDItemInstance& OutItem) const;

	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	int32 CountByItemId(FGameplayTag ItemId) const { return State.Container.CountByItemId(ItemId); }

	/** 카탈로그가 없으면 0이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	float GetTotalWeight() const;

	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	float GetMaxWeight() const { return State.Container.GetMaxWeight(); }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	int32 GetSlotCapacity() const { return State.Container.GetSlotCapacity(); }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	int32 GetRevision() const { return State.Revision; }

	// ── 서버 API ───────────────────────────────────────────────

	/** 묶음 전체를 담는다. 못 담으면 아무것도 바꾸지 않는다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory")
	EPDItemContainerResult ServerAddItem(const FPDItemInstance& Item);

	/** 새 ID로 아이템을 만들어 담는다. 보급·보상·시험용이다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory")
	EPDItemContainerResult ServerCreateItem(FGameplayTag ItemId, int32 Quantity);

	/** 이 종류를 수량만큼 쓴다. 모자라면 쓰지 않는다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory")
	EPDItemContainerResult ServerConsumeByItemId(FGameplayTag ItemId, int32 Quantity);

	/** 슬롯에서 수량을 꺼낸다. 버리기·장착처럼 다른 곳으로 옮길 때 쓴다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory")
	EPDItemContainerResult ServerRemoveFromSlot(int32 SlotIndex, int32 Quantity, FPDItemInstance& OutRemoved);

	/** 저장값으로 내용을 통째로 바꾼다. 검사를 통과할 때만 반영한다. */
	bool ServerRestore(const TArray<FPDItemContainerEntry>& Entries, FString& OutError);

	/**
	 * 클라이언트 요청을 처리한다. 명령 컴포넌트가 서버에서 부른다.
	 * Drop은 DropHandler가 바닥 아이템을 만든 뒤에만 인벤토리에서 뺀다. 없으면 NotAllowed다.
	 */
	FPDInventoryCommandResult ServerExecuteCommand(
		const FPDInventoryCommand& Command,
		const FPDInventoryDropHandler& DropHandler = FPDInventoryDropHandler());

	/**
	 * 카탈로그를 직접 지정한다. 비우면 게임 인스턴스의 카탈로그를 쓴다.
	 * 게임 인스턴스가 없는 자동화 테스트와 도구용이다.
	 */
	void SetCatalogOverride(UPDItemCatalog* InCatalog) { CatalogOverride = InCatalog; }

	const UPDItemCatalog* GetCatalog() const;

protected:
	/** 슬롯 수다. 0이면 제한 없음. 기본값은 가방 없는 기본 휴대량 시험값(8슬롯)이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory", meta = (ClampMin = "0"))
	int32 SlotCapacity = 8;

	/** 무게 한도(kg)다. 0이면 제한 없음. 기본값은 기본 휴대량 시험값(20kg)이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory", meta = (ClampMin = "0.0", Units = "kg"))
	float MaxWeight = 20.0f;

private:
	UPROPERTY(ReplicatedUsing = OnRep_State)
	FPDInventoryReplicatedState State;

	UPROPERTY(Transient)
	TObjectPtr<UPDItemCatalog> CatalogOverride;

	UFUNCTION()
	void OnRep_State();

	/** 서버(리슨 호스트 포함)에서만 true다. 클라이언트가 만든 로컬 액터의 권한은 인정하지 않는다. */
	bool HasServerAuthority() const;

	/** 바뀐 컨테이너를 반영하고 Revision을 올려 알린다. */
	void CommitContainer(FPDItemContainer&& NewContainer);
};
