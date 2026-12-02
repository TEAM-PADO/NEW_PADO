#pragma once

#include "CoreMinimal.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDItemContainer.generated.h"

class UPDItemCatalog;

/** 컨테이너 연산의 결과다. 실패하면 컨테이너는 바뀌지 않는다. */
UENUM(BlueprintType)
enum class EPDItemContainerResult : uint8
{
	Success,
	/** 잘못된 슬롯·수량이거나 정의와 맞지 않는 아이템이다. */
	InvalidRequest,
	/** 카탈로그에 없는 종류다. */
	UnknownItem,
	/** 쌓을 수 없는 아이템을 합치거나 나누려 했다. */
	NotStackable,
	/** 대상 스택이 이미 가득 찼다. */
	StackFull,
	/** 빈 슬롯이 모자란다. */
	NotEnoughSlots,
	/** 무게 한도를 넘는다. 무게로는 거절하지 않으므로 지금은 나오지 않는다(과적은 이동 속도로 처리한다). */
	OverWeight,
	/** 요청한 수량만큼 갖고 있지 않다. */
	NotEnoughQuantity,
	/** A worn container must be emptied before changing or removing it. */
	ContainerNotEmpty
};

/** 슬롯 하나에 놓인 스택이다. */
USTRUCT(BlueprintType)
struct PADO_API FPDItemContainerEntry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Inventory")
	int32 SlotIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Inventory")
	FPDItemInstance Item;
};

/**
 * 슬롯형 아이템 보관 공간의 값이다. 인벤토리, 창고, 시체, 상자, 바닥 물품이 모두 이 값을 쓴다.
 *
 * 한 스택이 한 슬롯을 쓰고, 슬롯 수에 한도를 둘 수 있다. 무게 한도는 담는 것을 막지 않고 과적인지만
 * 정한다. 모든 변경은 사본에서
 * 끝까지 검사한 뒤 한 번에 반영하므로, 실패하면 관련된 모든 컨테이너가 그대로다.
 * 묶음 전체를 담지 못하면 일부만 담지 않는다.
 *
 * ID 규칙: 새로 만들거나 나눈 스택만 새 InstanceId를 받는다. 옮기기·바꾸기는 ID와 장전 탄을
 * 그대로 두고, 합치면 받는 쪽 ID가 남는다.
 *
 * 이 값은 권한을 검사하지 않는다. 서버 권한·접근·요청 검증은 이 값을 소유한 컴포넌트가 한다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDItemContainer
{
	GENERATED_BODY()

	/** 슬롯 수 제한이 없다(개인 창고 등). */
	static constexpr int32 UnlimitedSlots = 0;

	/** 무게 제한이 없다. */
	static constexpr float UnlimitedWeight = 0.0f;

	FPDItemContainer() = default;
	FPDItemContainer(int32 InSlotCapacity, float InMaxWeight);

	int32 GetSlotCapacity() const { return SlotCapacity; }
	bool HasUnlimitedSlots() const { return SlotCapacity == UnlimitedSlots; }
	float GetMaxWeight() const { return MaxWeight; }
	bool HasUnlimitedWeight() const { return MaxWeight <= UnlimitedWeight; }

	/** 슬롯 순서로 정렬된 스택이다. 빈 슬롯은 항목이 없다. */
	const TArray<FPDItemContainerEntry>& GetEntries() const { return Entries; }
	int32 GetUsedSlotCount() const { return Entries.Num(); }
	bool IsEmpty() const { return Entries.IsEmpty(); }

	/** 없으면 nullptr이다. */
	const FPDItemInstance* FindBySlot(int32 SlotIndex) const;
	const FPDItemInstance* FindByInstanceId(const FGuid& InstanceId, int32* OutSlotIndex = nullptr) const;

	/** 비어 있는 첫 슬롯이다. 없으면 INDEX_NONE이다. */
	int32 FindFirstEmptySlot() const;

	/** 이 종류를 모든 스택에 걸쳐 합한 수량이다. */
	int32 CountByItemId(FGameplayTag ItemId) const;

	float GetTotalWeight(const UPDItemCatalog& Catalog) const;

	/** 무게 한도를 넘었는가. 한도가 없으면 언제나 false다. */
	bool IsOverweight(const UPDItemCatalog& Catalog) const;

	/**
	 * 묶음 전체를 담는다. 같은 종류 스택부터 채우고 남으면 앞쪽 빈 슬롯에 둔다. 빈 슬롯에
	 * 놓인 첫 스택은 들어온 ID를 유지하고, 한 스택에 다 들어가지 않아 더 생긴 스택은 새 ID를 받는다.
	 */
	EPDItemContainerResult TryAddAll(const FPDItemInstance& Incoming, const UPDItemCatalog& Catalog,
		const TSet<FGuid>* MergeableStacks = nullptr, TArray<FGuid>* OutChangedStacks = nullptr);

	/** Initial content generation only: close slot gaps without merging or changing item identities. */
	void CompactSlots();

	/** 슬롯에서 수량을 꺼낸다. 전부 꺼내면 ID와 장전 탄을 유지하고, 일부면 꺼낸 쪽이 새 ID를 받는다. */
	EPDItemContainerResult TryRemove(int32 SlotIndex, int32 Quantity, FPDItemInstance& OutRemoved);

	/** 빈 슬롯으로 옮긴다. */
	EPDItemContainerResult TryMove(int32 FromSlot, int32 ToSlot);

	/** 두 스택의 자리를 바꾼다. */
	EPDItemContainerResult TrySwap(int32 SlotA, int32 SlotB);

	/** 같은 종류 스택에 들어가는 만큼 합친다. 남은 수량은 원래 슬롯에 남는다. */
	EPDItemContainerResult TryMerge(
		int32 FromSlot,
		int32 ToSlot,
		const UPDItemCatalog& Catalog,
		int32& OutMovedQuantity);

	/** 수량(1 ~ 전체-1)을 떼어 같은 컨테이너의 첫 빈 슬롯에 새 스택으로 둔다. */
	EPDItemContainerResult TrySplit(
		int32 SlotIndex,
		int32 Quantity,
		const UPDItemCatalog& Catalog,
		int32& OutNewSlot);

	/** 이 종류를 여러 스택에 걸쳐 수량만큼 쓴다. 모자라면 아무것도 쓰지 않는다. 앞 슬롯부터 쓴다. */
	EPDItemContainerResult TryConsumeByItemId(FGameplayTag ItemId, int32 Quantity);

	/** 스택 전체를 다른 컨테이너로 옮긴다. 받는 쪽은 TryAddAll 규칙으로 담는다. */
	static EPDItemContainerResult TryTransferAll(
		FPDItemContainer& Source,
		int32 SourceSlot,
		FPDItemContainer& Destination,
		const UPDItemCatalog& Catalog);

	/** 스택 전체를 다른 컨테이너의 지정한 빈 슬롯으로 옮긴다. ID와 장전 탄을 유지한다. */
	static EPDItemContainerResult TryTransferToSlot(
		FPDItemContainer& Source,
		int32 SourceSlot,
		FPDItemContainer& Destination,
		int32 DestinationSlot,
		const UPDItemCatalog& Catalog);

	/**
	 * 이 ID의 장전 탄 수와 탄종을 바꾼다. 손에 든 무기의 탄 변화를 저장된 인스턴스에 반영할 때
	 * 쓴다. 정의의 탄창 범위나 규격에 맞지 않으면 거부한다.
	 */
	EPDItemContainerResult TrySetLoadedAmmo(
		const FGuid& InstanceId,
		int32 LoadedAmmo,
		FGameplayTag LoadedAmmoItemId,
		const UPDItemCatalog& Catalog);

	/**
	 * 이 종류를 수량만큼 넣되 슬롯이 허락하는 만큼만 넣는다. 같은 종류 스택부터 채우고
	 * 남으면 빈 슬롯에 새 ID 스택을 만든다. 넣은 수량을 돌려준다. 탄종을 바꿀 때 돌려받는
	 * 탄처럼 일부만 들어가도 되는 경우에 쓴다. 묶음 전체가 들어가야 하면 TryAddAll을 쓴다.
	 */
	int32 AddUpTo(FGameplayTag ItemId, int32 Quantity, const UPDItemCatalog& Catalog);

	/** 이 슬롯 번호가 컨테이너 범위 안인지다. */
	bool IsValidSlotIndex(int32 SlotIndex) const;

	/**
	 * 구조를 검사한다. 슬롯 범위와 중복, ID 중복, 인스턴스가 정의와 맞는지 본다.
	 * 무게는 정의가 바뀌면 달라질 수 있어서 보지 않는다.
	 */
	bool Validate(const UPDItemCatalog& Catalog, FString& OutError) const;

	/**
	 * 저장값 같은 항목 목록으로 내용을 통째로 바꾼다. 슬롯 순서로 정렬한 뒤 Validate를
	 * 통과할 때만 반영한다. 용량과 무게 한도는 그대로 둔다. ID를 새로 발급하거나 값을 고치지 않는다.
	 */
	bool TryRestore(
		const TArray<FPDItemContainerEntry>& InEntries,
		const UPDItemCatalog& Catalog,
		FString& OutError);

private:
	UPROPERTY()
	TArray<FPDItemContainerEntry> Entries;

	UPROPERTY()
	int32 SlotCapacity = UnlimitedSlots;

	UPROPERTY()
	float MaxWeight = UnlimitedWeight;

	int32 FindEntryIndex(int32 SlotIndex) const;
	FPDItemContainerEntry* FindEntry(int32 SlotIndex);
	void AddEntrySorted(int32 SlotIndex, const FPDItemInstance& Item);
};
