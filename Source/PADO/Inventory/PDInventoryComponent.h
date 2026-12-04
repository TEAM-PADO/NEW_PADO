#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"
#include "PADO/Inventory/Struct/PDPersonalItemSnapshot.h"
#include "PADO/Inventory/Struct/PDEquipmentGrant.h"
#include "PADO/Item/Trait/PDItemEquipmentTrait.h"
#include "PDInventoryComponent.generated.h"

class APawn;
class APDCharacterBase;
class APDWorldItemActor;
class UPDAbilitySourceComponent;
class UPDHeldItemComponent;
class UPDItemCatalog;
class UPDItemDefinition;
class UPDItemMagazineTrait;
class UPDLootContainerComponent;
class UPDAbilitySystemComponent;
struct FPDInventoryServiceTransaction;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDInventoryChangedSignature);

/**
 * Drop 명령이 꺼낸 아이템을 바닥에 내려놓는다. 내려놓았으면 true다.
 * false면 인벤토리는 바뀌지 않는다.
 */
DECLARE_DELEGATE_RetVal_OneParam(bool, FPDInventoryDropHandler, const FPDItemInstance& /*DroppedItem*/);

/** 무기에 넣을 수 있는 탄종 하나다. 탄종 교체 목록의 한 줄이다. */
USTRUCT(BlueprintType)
struct PADO_API FPDAmmoChoice
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PD|Inventory|Ammo")
	FGameplayTag ItemId;

	/** 인벤토리에 있는 수량이다. 0인 탄종은 목록에 넣지 않는다. */
	UPROPERTY(BlueprintReadOnly, Category = "PD|Inventory|Ammo")
	int32 Count = 0;
};

/** 인벤토리, 장착칸, 선택한 장착칸과 Revision을 한 복제 단위로 보낸다. 따로 도착하지 않는다. */
USTRUCT()
struct FPDInventoryReplicatedState
{
	GENERATED_BODY()
	/** Replicated with restored contents so observers cannot mistake login restoration for acquisition. */
	UPROPERTY() int32 ProfileRestoreRevision = INDEX_NONE;

	UPROPERTY()
	FPDItemContainer Container;

	/** 무기와 착용 장비의 장착칸이다. 보관 슬롯·무게 계산에서는 빠진다. */
	UPROPERTY()
	FPDItemContainer Equipment;

	/** Server-authored boundary between base storage and the worn-container sections. */
	UPROPERTY()
	int32 BaseSlotCapacity = 8;
	UPROPERTY()
	float BaseMaxWeight = 20.0f;

	/** Server-authored slot count of each worn container, in StorageEquipmentSlots order after base storage. */
	UPROPERTY()
	TArray<int32> WornStorageSlots;

	/** 손에 든 장착칸이다. 없으면 INDEX_NONE이다. 이 칸의 무기만 손에 액터로 있다. */
	UPROPERTY()
	int32 SelectedEquipmentSlot = INDEX_NONE;

	/**
	 * 퀵슬롯 3~6번(0~3)에 등록한 아이템 종류다. 빈 칸은 빈 태그다. 종류를 가리키기만 하고
	 * 아이템은 인벤토리에 그대로 있다. 보유량이 0이 되면 서버가 등록을 푼다.
	 */
	UPROPERTY()
	TArray<FGameplayTag> Quickslots;

	/**
	 * 손에 든 퀵슬롯이다. 없으면 INDEX_NONE이다. 장착칸 선택과 함께 있지 않다.
	 * 손에는 이 종류의 보여 주기용 액터를 든다.
	 */
	UPROPERTY()
	int32 SelectedQuickslot = INDEX_NONE;

	/**
	 * 개인 창고다. 레이드에 가져가는 물품이 아니며, 창고지기로 창고를 열었을 때만 인벤토리와 주고받는다.
	 * 무게 제한이 없다. 죽어도 시체로 가지 않는다.
	 */
	UPROPERTY()
	FPDItemContainer Stash;

	/** 개인별 1칸 안전주머니. 휴대 무게와 사망 손실에서 제외한다. */
	UPROPERTY()
	FPDItemContainer SafePocket;

	/** 서버가 내용을 바꿀 때마다 1씩 늘린다. 요청 결과와 화면 반영 시점을 맞추는 데 쓴다. */
	UPROPERTY()
	int32 Revision = 0;
};

/**
 * 공용 소지품·장착칸·퀵슬롯과 플레이어 개인 창고다. 플레이어는 PlayerState, AI는 캐릭터에 붙인다.
 *
 * 내용은 서버만 바꾸고 소유한 플레이어에게만 복제한다. 다른 플레이어는 내용을 받지 않는다.
 * 클라이언트는 `UPDInventoryCommandComponent`로 요청을 보내고, 서버가 검사해 반영한 결과를
 * 복제로 받는다. 줍기·사용·보상처럼 게임 규칙이 정하는 변경은 서버 API(Server*)로 한다.
 *
 * 장착칸의 무기는 인스턴스로 저장한다. 선택한 칸의 무기만 몸의 손에 액터로 만들어 들고,
 * 그 액터의 탄창 변화는 서버가 바로 장착칸 인스턴스에 적는다. 다른 칸의 무기는 보이지 않는다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDInventoryComponent();

	/** 손의 선택은 무기 2칸이며 전체 장착칸은 5칸이다. */
	static constexpr int32 WeaponSlotCount = 2;
	static constexpr int32 EquipmentSlotCount = 5;
	static constexpr int32 BodyArmorSlot = 3;
	static constexpr int32 BackpackSlot = 4;
	/**
	 * 착용한 Worn Container가 수납 칸을 더하는 장착칸이다. 더한 칸은 기본 칸 뒤에 이 순서로 이어진다.
	 * 칸마다 어느 장착칸 장비의 것인지 정해져 있고, 장비를 바꾸면 그 장비 칸의 물품만 영향을 받는다.
	 */
	static constexpr int32 StorageEquipmentSlots[] = { BackpackSlot, BodyArmorSlot };
	static EPDEquipmentType GetEquipmentSlotType(int32 Slot);
	static bool IsWeaponSlot(int32 Slot) { return Slot >= 0 && Slot < WeaponSlotCount; }
	bool CanEquipToSlot(const FPDItemInstance& Item, int32 Slot) const;
	int32 FindEquipmentSlotFor(const FPDItemInstance& Item, bool bRequireEmpty = true) const;

	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Backpack")
	int32 GetBaseSlotCapacity() const { return State.BaseSlotCapacity; }
	/** EquipmentSlot에 착용한 장비가 더한 칸 수다. 수납을 더하지 않으면 0이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Backpack")
	int32 GetStorageSlotCapacity(int32 EquipmentSlot) const;
	/** EquipmentSlot에 착용한 장비가 더한 칸의 첫 칸 번호다. 더한 칸이 없으면 INDEX_NONE이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Backpack")
	int32 GetStorageFirstSlot(int32 EquipmentSlot) const;
	/** InventorySlot이 속한 칸을 더한 장착칸이다. 기본 칸이거나 칸 밖이면 INDEX_NONE이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Backpack")
	int32 FindStorageEquipmentSlot(int32 InventorySlot) const;
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Backpack")
	int32 GetBackpackSlotCapacity() const { return GetStorageSlotCapacity(BackpackSlot); }

	/**
	 * 서버에서, 출처(Source)가 주는 기본 칸·휴대 무게 보너스를 정한다. 출처마다 따로 두고 모두 더한다. 0이면 그
	 * 출처를 지운다. 기본 칸 뒤의 배낭·조끼 칸 물품은 같은 구역의 같은 자리를 지킨다. 줄어서 물품이 칸 밖으로
	 * 밀리면 바꾸지 않고 false다.
	 */
	bool ServerSetBaseCapacityBonus(FName Source, int32 BonusSlots, float BonusWeight);
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Backpack")
	bool IsBackpackEmpty() const;
	/** Reconcile equipped stats, effects and exact passive grants after ASC init/reset or state changes. */
	void RefreshEquipmentEffects(bool bRestartPassives = false);
	/**
	 * 서버에서, 조종하는 몸의 착용 외형을 장착칸에 맞춘다. 상태를 반영할 때마다, 그리고 새 몸이 연결될 때
	 * 부른다. 착용 목록은 몸의 Equipment Visual Component가 모두에게 복제한다.
	 */
	void RefreshEquipmentVisuals() const;
	/** A passive's network-stable SourceObject is its definition; resolve its exact live instance here. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Equipment")
	bool GetEquipmentItemForAbility(const UGameplayAbility* Ability, FPDItemInstance& OutItem) const;

	/** 퀵슬롯 수다. 3~6번 키가 고른다. */
	static constexpr int32 QuickslotCount = 4;

	virtual void InitializeComponent() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 플레이어는 PlayerState, AI는 몸에 붙은 인벤토리를 찾는다. */
	static UPDInventoryComponent* FindForPawn(const APawn* Pawn);

	/** 인벤토리를 사용하는 현재 몸과 ASC다. 플레이어의 리스폰에도 현재 몸을 조회한다. */
	APDCharacterBase* GetCharacter() const;
	UPDAbilitySystemComponent* GetAbilitySystem() const;

	/**
	 * 서버의 AI·게임 규칙·BP가 현재 슬롯의 물품을 조작한다. 슬롯은 0부터 시작하며 TargetSlot=-1은 자동 선택이다.
	 * 장착·해제·사용·퀵슬롯·이동·버리기를 기존 명령 경로로 실행한다. 상자·창고 접근은 각 접근 경로를 사용한다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory")
	FPDInventoryCommandResult ServerRequestItemAction(EPDInventoryCommandType Type, int32 SourceSlot, int32 TargetSlot = -1, int32 Quantity = 0);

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

	/** 인벤토리 무게다. 장착칸은 빠진다. 카탈로그가 없으면 0이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	float GetTotalWeight() const;

	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	float GetMaxWeight() const { return State.Container.GetMaxWeight(); }

	/** 지금 무게에 따른 이동 속도 배율이다. 과적이 아니면 1이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	float GetCarryWeightSpeedScale() const;

	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	int32 GetSlotCapacity() const { return State.Container.GetSlotCapacity(); }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	int32 GetRevision() const { return State.Revision; }

	const FPDItemContainer& GetEquipment() const { return State.Equipment; }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Equipment")
	TArray<FPDItemContainerEntry> GetEquipmentEntries() const { return State.Equipment.GetEntries(); }

	/** 빈 장착칸이면 false다. 손에 든 무기의 장전 탄도 서버가 바로 적으므로 최신이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Equipment")
	bool GetEquippedItem(int32 EquipmentSlot, FPDItemInstance& OutItem) const;

	/** 손에 든 장착칸이다. 없으면 INDEX_NONE이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Equipment")
	int32 GetSelectedEquipmentSlot() const { return State.SelectedEquipmentSlot; }

	/**
	 * 이 무기에 넣을 수 있고 인벤토리에 1발 이상 있는 탄종이다. 고르는 순서(기본탄 먼저)로
	 * 정렬한다. 탄종 교체 목록(T)이 쓴다. 탄창이 없거나 규격이 없는 무기는 비어 있다.
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Ammo")
	TArray<FPDAmmoChoice> GetAmmoChoices(const UPDItemDefinition* WeaponDefinition) const;

	/** 퀵슬롯(0~3 = 3~6번)에 등록한 종류다. 빈 칸이나 범위 밖이면 빈 태그다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Quickslot")
	FGameplayTag GetQuickslotItemId(int32 Quickslot) const;

	/** 이 종류를 등록한 퀵슬롯이다. 없으면 INDEX_NONE이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Quickslot")
	int32 FindQuickslotFor(FGameplayTag ItemId) const;

	/** 손에 든 퀵슬롯이다. 없으면 INDEX_NONE이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Quickslot")
	int32 GetSelectedQuickslot() const { return State.SelectedQuickslot; }

	/**
	 * 재장전으로 넣을 탄종이다. 넣을 수 없으면 빈 태그다. 서버와 소유 클라이언트가 같이 쓴다.
	 * 요청한 탄종이 있으면(수동 교체) 맞는 규격에 1발 이상 있어야 한다. 없으면(R) 지금 탄종을
	 * 채우되 다 떨어졌으면 넣지 않고, 한 번도 장전하지 않은 무기는 가진 탄종 중 앞 순서를 고른다.
	 */
	FGameplayTag ResolveReloadAmmo(
		const UPDItemMagazineTrait& Magazine,
		int32 LoadedAmmo,
		FGameplayTag LoadedAmmoItemId,
		FGameplayTag RequestedAmmoItemId) const;

	// ── 개인 창고 조회 (서버·소유 클라이언트) ─────────────────────

	const FPDItemContainer& GetStash() const { return State.Stash; }

	const FPDItemContainer& GetSafePocket() const { return State.SafePocket; }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory|SafePocket")
	TArray<FPDItemContainerEntry> GetSafePocketEntries() const { return State.SafePocket.GetEntries(); }

	/** 안전주머니와 다른 공간 사이의 이동·합치기·교환. 외부 접근 권한은 명령 컴포넌트가 검사한다. */
	FPDInventoryCommandResult ServerExecuteSafePocketCommand(
		const FPDInventoryCommand& Command, UPDLootContainerComponent* LootContainer = nullptr);

	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Stash")
	TArray<FPDItemContainerEntry> GetStashEntries() const { return State.Stash.GetEntries(); }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Stash")
	int32 GetStashSlotCapacity() const { return State.Stash.GetSlotCapacity(); }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Stash")
	int32 CountInStash(FGameplayTag ItemId) const { return State.Stash.CountByItemId(ItemId); }

	/** 인벤토리와 창고를 합한 수량이다. 퀘스트 제출을 할 수 있는지 볼 때 쓴다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Stash")
	int32 CountIncludingStash(FGameplayTag ItemId) const;
	/** Quest material ownership includes the protected pocket; equipment is never submitted. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Quest")
	int32 CountForQuestSubmission(FGameplayTag ItemId) const;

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

	/** 저장값으로 인벤토리 내용을 통째로 바꾼다. 검사를 통과할 때만 반영한다. 장착칸은 그대로다. */
	bool ServerRestore(const TArray<FPDItemContainerEntry>& Entries, FString& OutError);

	/**
	 * 묶음 전체를 창고에 담는다(퀘스트 보상 등). 스택 한도를 넘는 수량은 나눠 담는다. 다 담지 못하면
	 * 아무것도 바꾸지 않는다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory|Stash")
	EPDItemContainerResult ServerAddToStash(const FPDItemInstance& Item);

	/** 새 ID로 아이템을 만들어 창고에 담는다. 퀘스트 보상·시험용이다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory|Stash")
	EPDItemContainerResult ServerCreateInStash(FGameplayTag ItemId, int32 Quantity);

	/**
	 * 이 종류를 수량만큼 쓴다. 인벤토리에서 먼저 쓰고 모자란 만큼 창고에서 쓴다(퀘스트 제출). 둘을
	 * 합쳐도 모자라면 아무것도 쓰지 않는다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory|Stash")
	EPDItemContainerResult ServerConsumeFromInventoryThenStash(FGameplayTag ItemId, int32 Quantity);

	// ── 저장 스냅샷 ─────────────────────────────────────────────

	/** 지금 개인 물품 상태의 값 사본이다. 손에 든 무기의 지금 장전 탄도 담는다. 서버에서 부른다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Inventory|Snapshot")
	FPDPersonalItemSnapshot MakeSnapshot() const;

	/**
	 * 이 스냅샷을 되살릴 수 있는지 본다. 버전, 모르는 아이템, 칸 범위·중복, 인벤토리·장착칸·창고 전체의
	 * ID 중복, 장착칸의 무기 외 아이템, 퀵슬롯 종류(등록할 수 있는 종류인지, 한 종류가 두 번인지)를 본다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Inventory|Snapshot")
	bool ValidateSnapshot(const FPDPersonalItemSnapshot& Snapshot, FString& OutError) const;

	/**
	 * 스냅샷으로 개인 물품 상태를 통째로 바꾼다. 검사를 통과할 때만 바꾸고, 실패하면 아무것도 바꾸지
	 * 않는다. 손에 든 무기·퀵슬롯 아이템은 액터를 없애 빈손으로 시작한다. 퀵슬롯 등록은 되살리되,
	 * 인벤토리에 없는 종류의 등록은 풀린다(등록은 인벤토리 보유량 기준이다).
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory|Snapshot")
	bool ServerApplySnapshot(const FPDPersonalItemSnapshot& Snapshot, FString& OutError, bool bProfileRestore = false);
	int32 GetProfileRestoreRevision() const { return State.ProfileRestoreRevision; }

	/**
	 * 클라이언트 요청을 처리한다. 명령 컴포넌트가 서버에서 부른다.
	 * 정거장 버리기는 장비·내용물 전체를 휴지통 사본에 담은 뒤 함께 반영한다.
	 * 정거장 밖에서는 DropHandler가 바닥 아이템을 만든 뒤에만 인벤토리에서 뺀다.
	 * 장착칸 조작은 손에 든 무기를 선택에 맞춰 넣고 꺼낸다.
	 */
	FPDInventoryCommandResult ServerExecuteCommand(
		const FPDInventoryCommand& Command,
		const FPDInventoryDropHandler& DropHandler = FPDInventoryDropHandler());

	/** 상자·시체와 주고받는 요청(TakeFromContainer 등)인가. */
	static bool IsContainerCommand(EPDInventoryCommandType Type);

	/**
	 * 열어 둔 컨테이너와 아이템을 주고받는다. 명령 컴포넌트가 이 플레이어의 열람 세션 컨테이너로
	 * 부른다. 두 쪽 사본에서 끝까지 검사한 뒤 함께 반영하므로, 실패하면 둘 다 그대로다. 가져오기는
	 * 이 플레이어가 정체를 확인한 아이템만 된다. 넣은 종류는 이 플레이어에게 확인된 것으로 둔다.
	 */
	FPDInventoryCommandResult ServerExecuteContainerCommand(
		const FPDInventoryCommand& Command,
		UPDLootContainerComponent& LootContainer);

	/** 개인 창고 요청(TakeFromStash 등)인가. */
	static bool IsStashCommand(EPDInventoryCommandType Type);

	/** 창고 정렬의 종류 순서다(무기 0 → 장비 → 탄약 → 소모품 → 재료 → 기타). 아이템 ID 태그의 갈래로 정한다. */
	static int32 GetSortCategory(const FGameplayTag& ItemId);

	/**
	 * 창고 요청을 처리한다. 명령 컴포넌트가 창고를 열어 둔 플레이어의 요청만 넘긴다. 인벤토리·장착칸·
	 * 창고를 한 사본에서 끝까지 검사한 뒤 함께 반영하므로, 실패하면 모두 그대로다.
	 */
	FPDInventoryCommandResult ServerExecuteStashCommand(const FPDInventoryCommand& Command,
		const FPDInventoryDropHandler& DropHandler = FPDInventoryDropHandler());

	/**
	 * 장착칸(손의 무기 포함)과 인벤토리의 아이템을 모두 이 컨테이너로 옮긴다. 죽어서 시체가 될 때 쓴다.
	 * 장착칸부터, 그다음 인벤토리를 슬롯 순서로 옮긴다. 퀵슬롯 등록과 손의 선택은 풀고, 손의 무기·퀵슬롯
	 * 액터는 떨어뜨리지 않고 없앤다. 담지 못한 아이템은 그대로 남기고 경고를 남긴다. 옮긴 묶음 수다.
	 */
	int32 ServerMoveAllIntoContainer(UPDLootContainerComponent& LootContainer);

	/**
	 * 장착칸을 골라 그 무기를 손에 든다(1·2번 키). 지금 든 장착 무기는 넣는다.
	 * 빈 칸, 이미 든 칸, 손을 쓸 수 없을 때, 장착칸에 없는 물건을 들고 있을 때는 아무것도
	 * 바꾸지 않는다. 손의 무기가 바뀌었으면 true다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory|Equipment")
	bool ServerSelectEquipmentSlot(int32 EquipmentSlot);

	/**
	 * 퀵슬롯을 골라 그 종류를 손에 든다(3~6번 키). 지금 든 장착 무기는 넣는다. 빈 칸, 보유량이
	 * 없는 칸, 이미 든 칸, 손을 쓸 수 없을 때, 장착 무기·퀵슬롯 아이템이 아닌 물건을 들고 있을
	 * 때는 아무것도 바꾸지 않는다. 손에는 보여 주기용 액터를 들고 아이템은 인벤토리에 그대로
	 * 둔다. 손의 아이템이 바뀌었으면 true다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Inventory|Quickslot")
	bool ServerSelectQuickslot(int32 Quickslot);

	/**
	 * 손에 든 퀵슬롯 아이템 액터가 손을 떠났다(사망 등으로 없어짐). 액터가 부른다.
	 * 지금 고른 칸의 종류면 선택을 푼다. 등록은 그대로다.
	 */
	void HandleQuickslotItemLeftHand(FGameplayTag ItemId);

	/**
	 * 바닥 아이템을 빈 호환 장착칸에 넣거나 인벤토리에 담는다. 무기는 손이 비어 있으면
	 * 그 칸을 골라 이 액터를 그대로 손에 든다.
	 * bOutHeld가 false면 바닥 액터는 더 쓰지 않으므로 호출자가 없앤다.
	 */
	EPDItemContainerResult ServerPickUpWorldItem(APDWorldItemActor& Item, UPDHeldItemComponent& Hand, bool& bOutHeld);

	/**
	 * 손에 든 장착 무기가 손을 떠났다. 무기 액터가 부른다.
	 * 바닥에 놓였으면 장착칸에서 뺀다. 액터가 없어진 것이면(넣기 등) 장전 탄만 적는다.
	 * 어느 쪽이든 그 칸이 선택돼 있었으면 선택을 푼다.
	 */
	void HandleEquippedWeaponLeftHand(const FPDItemInstance& Weapon, bool bLeftOnGround);

	/** 손에 든 장착 무기의 장전 탄이 바뀌었다. 무기 액터가 서버에서 부른다. */
	void RecordEquippedAmmo(const FGuid& InstanceId, int32 LoadedAmmo, FGameplayTag LoadedAmmoItemId);

	/**
	 * 재장전 완료 시 탄을 정산한다. 재장전 완료 시점에만 부른다.
	 * 고른 탄종을 인벤토리에서 탄창이 찰 때까지 꺼낸다(모자라면 있는 만큼). 탄종을 바꾸면
	 * 들어 있던 탄을 돌려받아 들어가는 만큼 인벤토리에 넣고, 나머지는 몸 앞 바닥에 내려놓는다.
	 * 정산 뒤 탄창의 탄 수와 탄종을 돌려준다. 정산하지 못했으면 false고 아무것도 바뀌지 않는다.
	 */
	bool ServerSettleReload(
		const UPDItemMagazineTrait& Magazine,
		int32 LoadedAmmo,
		FGameplayTag LoadedAmmoItemId,
		FGameplayTag TargetAmmoItemId,
		int32& OutLoadedAmmo,
		FGameplayTag& OutLoadedAmmoItemId);

	/** 인벤토리에서 바닥에 내려놓거나 장착 무기를 손에 만들 때 쓰는 액터 클래스다. */
	TSubclassOf<APDWorldItemActor> GetWorldItemClass() const;

	/**
	 * 카탈로그를 직접 지정한다. 비우면 게임 인스턴스의 카탈로그를 쓴다.
	 * 게임 인스턴스가 없는 자동화 테스트와 도구용이다.
	 */
	void SetCatalogOverride(UPDItemCatalog* InCatalog) { CatalogOverride = InCatalog; }

	const UPDItemCatalog* GetCatalog() const;
	/** NPC server only: validate copies, update both stores once, then notify. No RPC or equipment changes. */
	EPDItemContainerResult ServerApplyServiceTransaction(const FPDInventoryServiceTransaction& Transaction,
		bool& bOutDeliveredToStash, TFunction<void()> BeforeNotify = {});
	/** Same plan as commit, without mutating state. Used by shared quest submission evaluation. */
	EPDItemContainerResult PreviewServiceTransaction(const FPDInventoryServiceTransaction& Transaction, bool& bOutDeliveredToStash) const;

protected:
	/** 슬롯 수다. 0이면 제한 없음. 기본값은 가방 없는 기본 휴대량 시험값(8슬롯)이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory", meta = (ClampMin = "0"))
	int32 SlotCapacity = 8;

	/** 무게 한도(kg)다. 0이면 제한 없음. 넘겨도 담을 수 있고 과적이 된다. 기본값은 기본 휴대량 시험값(20kg)이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory", meta = (ClampMin = "0.0", Units = "kg"))
	float MaxWeight = 20.0f;

	/** 무게 한도를 조금이라도 넘었을 때의 이동 속도 배율이다(사용자 결정 2026-12-02). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory|Overweight", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OverweightStartSpeedScale = 0.8f;

	/** 과적이 가장 심할 때의 이동 속도 배율이다. 더 무거워져도 이 아래로 내려가지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory|Overweight", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OverweightMinSpeedScale = 0.5f;

	/** 가장 느려지는 무게다. 무게 한도에 대한 비율이며, 한도에서 여기까지 배율이 직선으로 줄어든다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory|Overweight", meta = (ClampMin = "1.0"))
	float OverweightMinSpeedWeightRatio = 1.5f;

	/** 인벤토리에서 버린 아이템과 손에 꺼낸 장착 무기의 액터 클래스다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory")
	TSubclassOf<APDWorldItemActor> WorldItemClass;

	/** 개인 창고 칸 수다. 초기값 200칸(사용자 결정 2026-10-08). 창고에는 무게 제한이 없다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Inventory|Stash", meta = (ClampMin = "1"))
	int32 StashSlotCapacity = 200;

private:
	EPDItemContainerResult PlanServiceTransaction(const FPDInventoryServiceTransaction& Transaction,
		FPDInventoryReplicatedState& OutPlan, bool& bOutDeliveredToStash) const;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** PreviousBaseSlotCapacity: Plan.Container를 만든 기본 칸 수. 기본 칸이 바뀔 때만 준다. */
	EPDItemContainerResult PlanEquipmentStorage(FPDInventoryReplicatedState& Plan, const UPDItemCatalog& Catalog, bool bCheckRemoval = true,
		TArray<FPDItemInstance>* OutOverflow = nullptr, int32 PreviousBaseSlotCapacity = INDEX_NONE) const;
	/** Moves every item stored in the worn container of EquipmentSlot out of Plan.Container, highest slot first. */
	void TakeStoredItems(FPDInventoryReplicatedState& Plan, int32 EquipmentSlot, TArray<FPDItemInstance>& OutItems) const;
	/** Spawn a complete overflow batch; destroy every created actor if any spawn fails. */
	bool SpawnStorageOverflow(const TArray<FPDItemInstance>& Items, TArray<APDWorldItemActor*>& OutSpawned) const;
	/** 정거장 버리기의 원본·목적지를 모두 계획한 뒤 반영한다. 바닥 생성 처리기를 사용하지 않는다. */
	FPDInventoryCommandResult ExecuteStationDiscard(const FPDInventoryCommand& Command);
	/** 정거장의 초과 물품도 휴지통에 계획한다. 정거장 밖/빈 목록은 OutTrash=nullptr이다. */
	EPDItemContainerResult PlanStationTrashItems(const TArray<FPDItemInstance>& Items,
		UPDLootContainerComponent*& OutTrash, FPDItemContainer& OutPlan, int32 PreferredSlot = INDEX_NONE) const;
	bool RestoreSnapshotPlan(const FPDPersonalItemSnapshot& Snapshot, FPDInventoryReplicatedState& Plan, FString& OutError) const;
	void InterruptEquipmentChange();
	void RevokeEquipmentGrant(FPDEquipmentGrant& Grant);
	void ClearEquipmentEffects();
	/** 과적 이동 속도 효과를 지금 무게에 맞춘다. 과적이 아니면 뗀다. RefreshEquipmentEffects가 부른다. */
	void RefreshOverweightEffect(UPDAbilitySystemComponent& ASC);
	UPROPERTY(Transient)
	TArray<FPDEquipmentGrant> EquipmentGrants;
	TWeakObjectPtr<UPDAbilitySystemComponent> EquipmentAbilitySystem;
	FActiveGameplayEffectHandle EquipmentStatHandle;
	FActiveGameplayEffectHandle OverweightHandle;
	float AppliedOverweightScale = 1.0f;
	TArray<FPDEquipmentStatModifier> AppliedEquipmentStats;
	bool bRefreshingEquipment = false;
	bool bEquipmentRefreshPending = false;

	UPROPERTY(ReplicatedUsing = OnRep_State)
	FPDInventoryReplicatedState State;

	/** 서버 전용. 출처별 기본 칸·휴대 무게 보너스다. State의 기본 칸·무게는 이것의 합을 더한 값이다. */
	struct FBaseCapacityBonus
	{
		int32 Slots = 0;
		float Weight = 0.0f;
	};
	TMap<FName, FBaseCapacityBonus> BaseCapacityBonuses;

	UPROPERTY(Transient)
	TObjectPtr<UPDItemCatalog> CatalogOverride;

	UFUNCTION()
	void OnRep_State();

	/** 서버(리슨 호스트 포함)에서만 true다. 클라이언트가 만든 로컬 액터의 권한은 인정하지 않는다. */
	bool HasServerAuthority() const;

	/** 바뀐 상태를 반영하고 Revision을 올려 알린다. */
	void CommitState(FPDInventoryReplicatedState&& NewState, TFunction<void()> BeforeNotify = {});

	/** 바뀐 인벤토리 컨테이너만 반영한다. */
	void CommitContainer(FPDItemContainer&& NewContainer);

	/**
	 * Shared equipment transaction for the bag, stash and loot containers. Replacement returns the old item to
	 * the bag. Callers validate final storage before committing; ordinary loot dragging still requires an empty slot.
	 */
	EPDItemContainerResult PlanTakeEquipmentToSlot(
		FPDItemContainer& From,
		int32 FromSlot,
		int32 EquipmentSlot,
		FPDInventoryReplicatedState& Plan,
		const UPDItemCatalog& Catalog,
		bool bAllowSwap = false) const;

	/** 장착칸 조작을 계획 상태에 적용한다. Equip·Unequip·MoveEquipment·DropEquipment(손에 없는 칸)만 다룬다. */
	EPDItemContainerResult PlanEquipmentCommand(
		const FPDInventoryCommand& Command,
		const UPDItemCatalog& Catalog,
		FPDInventoryReplicatedState& Plan) const;

	/** 이 플레이어가 지금 조종하는 몸의 손이다. 몸이 없으면 null이다. */
	UPDHeldItemComponent* FindBodyHand() const;

	/**
	 * 손에 이 인벤토리의 장착 무기나 퀵슬롯 아이템이 아닌 물건이 있는가. 있으면 장착칸·퀵슬롯
	 * 선택이 손을 바꾸지 않는다.
	 */
	bool IsHandHoldingOtherItem(const UPDHeldItemComponent& Hand) const;

	/** 손의 액터가 지금 선택(장착칸 또는 퀵슬롯)과 같은 아이템인가. */
	bool IsHeldSelection(const APDWorldItemActor& Held) const;

	/** 퀵슬롯 등록·해제 요청을 처리한다. */
	FPDInventoryCommandResult ExecuteQuickslotCommand(const FPDInventoryCommand& Command, const UPDItemCatalog& Catalog);

	/** 가방의 소모품 사용을 시작한다. 원본 확인은 호출 전에 끝난 상태다. 인벤토리 내용은 바꾸지 않는다. */
	FPDInventoryCommandResult ExecuteUseCommand(const FPDItemInstance& Source, const UPDItemCatalog& Catalog);

	/** 손에 들지 않은 아이템의 사용 동작을 부여하는 공급원이다. 서버에서 처음 쓸 때 만든다. */
	UPROPERTY(Transient)
	TObjectPtr<UPDAbilitySourceComponent> BagUseSource;

	/** 보유량이 0인 종류의 등록을 푼다. 그 칸을 들고 있었으면 선택도 푼다. */
	static void ClearEmptyQuickslots(FPDInventoryReplicatedState& Plan);

	/** 손에 든 퀵슬롯 아이템이 지금 선택과 맞지 않으면 없앤다. 새로 들지는 않는다. */
	void PutAwayStaleQuickslotItem();

	/** 몸 앞 바닥에 이 종류를 수량만큼(스택 한도씩 나눠) 내려놓는다. 놓지 못한 수량을 돌려준다. */
	int32 DropOnGround(FGameplayTag ItemId, int32 Quantity, const UPDItemCatalog& Catalog);

	/** 손에 든 장착 무기의 지금 장전 탄을 계획 상태에 적는다. 다른 곳으로 옮기기 전에 부른다. */
	void RecordHeldWeaponAmmo(FPDInventoryReplicatedState& Plan, const UPDItemCatalog& Catalog) const;

	/**
	 * 손을 선택한 장착칸이나 퀵슬롯에 맞춘다. 맞지 않는 장착 무기·퀵슬롯 아이템은 넣고(액터를
	 * 없애고), 선택한 칸의 무기나 퀵슬롯 종류의 보여 주기용 액터를 만들어 든다. 들지 못하면 선택을
	 * 푼다. 서버에서 상태를 반영한 뒤 부른다.
	 */
	void SyncHandWithSelection();
};
