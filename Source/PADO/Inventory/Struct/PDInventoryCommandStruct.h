#pragma once

#include "CoreMinimal.h"
#include "Misc/Guid.h"
#include "PADO/Inventory/PDItemContainer.h"
#include "PDInventoryCommandStruct.generated.h"

/**
 * 클라이언트가 요청할 수 있는 인벤토리 조작이다. 생성·삭제·용량 변경은 서버만 한다.
 * 슬롯은 따로 적지 않으면 인벤토리 슬롯이다. Equipment가 붙은 조작은 장착칸(0·1)을, Stash가 붙은
 * 조작은 개인 창고 칸을 쓴다.
 */
UENUM(BlueprintType)
enum class EPDInventoryCommandType : uint8
{
	/** 빈 슬롯으로 옮긴다. */
	Move,
	/** 두 스택의 자리를 바꾼다. */
	Swap,
	/** 같은 종류 스택에 들어가는 만큼 합친다. */
	Merge,
	/** 수량을 떼어 첫 빈 슬롯에 둔다. */
	Split,
	/** 수량(1~전체)을 버린다. 정거장은 공용 휴지통, 정거장 밖은 몸 앞 바닥이다. */
	Drop,
	/**
	 * 인벤토리 슬롯(Source)의 무기를 장착칸(Target)에 넣는다. 장착칸이 차 있으면 그 무기는
	 * 비게 된 인벤토리 슬롯으로 간다(무게가 넘으면 거절). 손이 비어 있으면 넣은 무기를 바로 든다.
	 */
	Equip,
	/**
	 * 장착칸(Source)의 무기를 인벤토리로 뺀다. Target이 있으면 그 빈 슬롯, INDEX_NONE이면
	 * 첫 빈 슬롯이다. 자리나 무게가 없으면 거절하고 장착을 유지한다.
	 */
	Unequip,
	/** 장착칸(Source)의 무기를 다른 장착칸(Target)으로 옮기거나 맞바꾼다. 손의 무기는 그대로다. */
	MoveEquipment,
	/** 장착칸(Source)의 장비를 버린다. 정거장은 내용물과 함께 휴지통, 밖에서는 기존 바닥 드롭이다. */
	DropEquipment,
	/**
	 * 인벤토리 슬롯(Source)의 아이템 종류를 퀵슬롯(Target, 0~3 = 3~6번)에 등록한다. 등록할 수 있는
	 * 아이템만 받고, 이미 다른 번호에 있는 종류는 이전 등록을 풀고 새 번호로 옮긴다. 새 번호에
	 * 다른 종류가 있으면 바꾼다. 손에 든 종류를 옮기면 선택도 따라간다. 아이템의 위치·수량·무게는 바뀌지 않는다.
	 */
	RegisterQuickslot,
	/** 퀵슬롯(Target)의 등록을 푼다. 그 칸을 손에 들고 있었으면 빈손이 된다. */
	UnregisterQuickslot,
	/**
	 * 열어 둔 컨테이너(상자·시체)의 칸(Source)에서 스택 전체를 인벤토리로 가져온다. Target이 빈
	 * 슬롯이면 그 자리, INDEX_NONE이거나 차 있으면 같은 종류 스택부터 채우고 앞쪽 빈 슬롯에 둔다.
	 * 전부 담을 수 없으면 거절한다. 정체를 확인하지 않은 아이템은 가져올 수 없다.
	 */
	TakeFromContainer,
	/**
	 * 열어 둔 컨테이너의 무기(Source)를 장착칸(Target)에 넣는다. INDEX_NONE이면 첫 빈 장착칸이다.
	 * 장착칸이 차 있으면 거절한다. 손이 비어 있으면 넣은 무기를 바로 든다.
	 */
	TakeFromContainerToEquipment,
	/**
	 * 인벤토리 슬롯(Source)의 스택 전체를 열어 둔 컨테이너에 넣는다. Target이 빈 칸이면 그 자리,
	 * INDEX_NONE이거나 차 있으면 같은 종류 스택부터 채우고 앞쪽 빈 칸에 둔다.
	 */
	PutIntoContainer,
	/** 장착칸(Source)의 무기를 열어 둔 컨테이너에 넣는다. 손에 든 무기면 손에서 넣는다. Target은 PutIntoContainer와 같다. */
	PutEquipmentIntoContainer,
	/**
	 * 개인 창고의 칸(Source)에서 스택 전체를 인벤토리로 꺼낸다. 창고를 열어 둔 동안만 된다. Target은
	 * TakeFromContainer와 같다(빈 슬롯이면 그 자리, 아니면 같은 종류부터 채우고 앞쪽 빈 슬롯).
	 */
	TakeFromStash,
	/** 창고의 무기(Source)를 장착칸(Target, INDEX_NONE이면 첫 빈 칸)에 넣는다. 빈 장착칸만 된다. 손이 비어 있으면 바로 든다. */
	TakeFromStashToEquipment,
	/** 인벤토리 슬롯(Source)의 스택 전체를 창고에 넣는다. Target이 빈 칸이면 그 자리, 아니면 같은 종류부터 채우고 앞쪽 빈 칸이다. */
	PutIntoStash,
	/** 장착칸(Source)의 무기를 창고에 넣는다. 손에 든 무기면 손에서 넣는다. Target은 PutIntoStash와 같다. */
	PutEquipmentIntoStash,
	/** 창고 안에서 빈 칸(Target)으로 옮긴다. */
	MoveInStash,
	/** 창고 안에서 두 스택의 자리를 바꾼다. */
	SwapInStash,
	/** 창고 안에서 같은 종류 스택(Target)에 들어가는 만큼 합친다. */
	MergeInStash,
	/** 창고 안에서 수량을 떼어 첫 빈 칸에 둔다. */
	SplitInStash,
	/**
	 * 인벤토리 슬롯(Source)의 소모품을 손에 들지 않고 바로 쓴다. 퀵슬롯에 등록할 수 있는 종류만 받는다.
	 * 이 요청은 사용을 시작만 한다. 수량은 사용이 끝날 때 아이템의 사용 동작이 줄인다.
	 */
	UseItem,
	/**
	 * 창고 전체를 정렬한다. 같은 아이템의 덜 찬 묶음을 최대 묶음 수량까지 합친 뒤 종류(무기→장비→탄약→
	 * 소모품→재료→기타) → 이름 → 수량 많은 순으로 앞칸부터 다시 채운다. Source·Target은 쓰지 않는다.
	 */
	SortStash,
	/** SourceLocation과 TargetLocation 중 한쪽은 반드시 SafePocket이다. Quantity=0은 전체다. */
	TransferSafePocket,
	/** 개인 창고에서 지정 수량을 버린다. 정거장에서는 공용 휴지통으로 이동한다. */
	DropFromStash,
	UnloadAmmo,
	UnloadAmmoInStash,
	/** 장착 무기의 탄약을 가방으로 반환하고 손의 탄창도 비운다. */
	UnloadAmmoFromEquipment,
	/** 열어 둔 상자·시체 안에서 탄약을 같은 보관함으로 반환한다. */
	UnloadAmmoInContainer,
	/** 열어 둔 상자·시체 안에서 수량을 나눈다. */
	SplitInContainer,
	/** Move carried stacks to the explicitly opened stash; equipped gear and safe pocket are excluded. */
	StoreAllInStash
};

UENUM(BlueprintType)
enum class EPDInventoryLocation : uint8
{
	Inventory,
	Equipment,
	SafePocket,
	Stash,
	LootContainer
};

/** 요청을 처리한 결과다. */
UENUM(BlueprintType)
enum class EPDInventoryCommandStatus : uint8
{
	/** 반영했다. */
	Applied,
	/** 검사는 통과했지만 컨테이너가 거부했다. 이유는 ContainerResult에 있다. */
	Rejected,
	/** 요청을 만든 뒤 내용이 바뀌었다. 최신 상태로 다시 요청해야 한다. */
	Stale,
	/** 서버가 아니거나, 지금 이 조작을 할 수 없다(몸이 없거나 손을 쓸 수 없을 때의 버리기 등). */
	NotAllowed,
	/** 아이템 카탈로그가 준비되지 않았다. */
	NotReady,
	/** 바닥 아이템을 만들지 못했다. 인벤토리는 그대로다. */
	DropFailed,
	StationTrashFull
};

/**
 * 클라이언트가 보내는 인벤토리 조작 요청이다.
 *
 * 화면에서 본 원본·대상 슬롯의 아이템 ID와 수량을 함께 보낸다. 서버는 지금 상태가 그
 * 기대와 같을 때만 반영하므로, 그사이 다른 요청이나 서버 변경으로 내용이 바뀌었으면
 * 잘못된 아이템을 옮기지 않고 Stale로 거부한다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDInventoryCommand
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	EPDInventoryCommandType Type = EPDInventoryCommandType::Move;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	int32 SourceSlot = INDEX_NONE;

	/** 원본 슬롯에 있다고 본 아이템 ID다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	FGuid ExpectedSourceId;

	/** 원본 슬롯에 있다고 본 수량이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	int32 ExpectedSourceQuantity = 0;

	/**
	 * Move·Swap·Merge·Equip·Unequip·MoveEquipment의 대상 슬롯이다. Split(첫 빈 슬롯),
	 * Drop, DropEquipment는 쓰지 않는다. Equip·MoveEquipment는 장착칸 번호다.
	 * RegisterQuickslot·UnregisterQuickslot은 퀵슬롯 번호(0~3)다.
	 * TakeFromContainer는 인벤토리 슬롯, TakeFromContainerToEquipment는 장착칸, Put*IntoContainer는
	 * 컨테이너 칸이다(Source는 컨테이너 칸·인벤토리 슬롯·장착칸). 창고 요청(*Stash)도 같은 방식이고,
	 * 창고 안의 Move·Swap·MergeInStash는 Source·Target 모두 창고 칸이다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	int32 TargetSlot = INDEX_NONE;

	/** 대상 슬롯에 있다고 본 아이템 ID다. 빈 슬롯으로 보낼 때(Move, 빈 칸 Equip 등)는 비워 둔다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	FGuid ExpectedTargetId;

	/** Split으로 떼어 내거나 Drop으로 버릴 수량이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	int32 Quantity = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	EPDInventoryLocation SourceLocation = EPDInventoryLocation::Inventory;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	EPDInventoryLocation TargetLocation = EPDInventoryLocation::SafePocket;

	/** 같은 종류도 합치지 않고 교환한다(Ctrl 드래그). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	bool bForceSwap = false;

	/** Context-menu equipment requests may replace occupied slots; overflow rejects the whole request. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PD|Inventory")
	bool bAllowEquipmentSwap = false;

	/** A delayed menu/quantity request must still refer to the same opened loot container. */
	UPROPERTY()
	TObjectPtr<class UPDLootContainerComponent> ExpectedContainer = nullptr;
	/** Whole-inventory operations validate the snapshot rather than a single source slot. */
	UPROPERTY() int32 ExpectedRevision = INDEX_NONE;
};

/**
 * 요청 처리 결과다. 요청한 클라이언트에만 보낸다.
 *
 * 결과보다 인벤토리 복제가 늦게 도착할 수 있다. 화면은 인벤토리 Revision이 이 결과의
 * Revision 이상이 될 때 반영 완료로 보면 된다. 결과로 화면 상태를 직접 덮어쓰지 않는다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDInventoryCommandResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category = "PD|Inventory") int32 AffectedStacks = 0;
	UPROPERTY(BlueprintReadOnly, Category = "PD|Inventory") int32 RemainingStacks = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Inventory")
	int32 RequestId = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Inventory")
	EPDInventoryCommandStatus Status = EPDInventoryCommandStatus::NotReady;

	/** Status가 Rejected일 때 컨테이너가 거부한 이유다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Inventory")
	EPDItemContainerResult ContainerResult = EPDItemContainerResult::Success;

	/** 처리 직후 인벤토리 Revision이다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Inventory")
	int32 Revision = 0;
};
