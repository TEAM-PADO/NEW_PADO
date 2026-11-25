#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"
#include "PDInventoryCommandComponent.generated.h"

class APawn;
class APDCharacterBase;
class APDServiceNPC;
class APDWorldItemActor;
class APlayerState;
class UPDInventoryComponent;
class UPDLootContainerComponent;
class UPDStashAccessComponent;
struct FPDStationSnapshot;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FPDInventoryCommandCompletedSignature,
	const FPDInventoryCommandResult&,
	Result);

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDOpenedContainerChangedSignature);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FPDPickupRejectedSignature,
	FGameplayTag,
	ItemId,
	EPDItemContainerResult,
	Reason);

/**
 * 플레이어의 인벤토리 조작 요청을 서버로 보낸다. `APDPlayerController`에 붙는다.
 *
 * 인벤토리는 PlayerState에 있지만 클라이언트가 RPC를 보낼 수 있는 것은 자기
 * PlayerController이므로 요청은 여기서 나간다. 서버는 요청을 보낸 컨트롤러의 PlayerState
 * 인벤토리만 조작한다. 리슨 서버 호스트는 RPC 없이 바로 처리한다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDInventoryCommandComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDInventoryCommandComponent();

	/** 이 몸을 조종하는 플레이어의 명령 컴포넌트다. 플레이어 컨트롤러가 아니면 null이다. */
	static UPDInventoryCommandComponent* FindForPawn(const APawn* Pawn);

	/**
	 * 요청을 보낸다. 반환값은 이 요청의 번호이며 결과에 같은 번호가 붙는다.
	 * 결과는 OnCommandCompleted로 온다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Inventory")
	int32 SubmitCommand(const FPDInventoryCommand& Command);

	/** 이 플레이어가 보낸 요청의 처리 결과다. 요청한 머신에서만 알린다. */
	UPROPERTY(BlueprintAssignable, Category = "PD|Inventory")
	FPDInventoryCommandCompletedSignature OnCommandCompleted;

	/** 요청을 처리할 인벤토리다. 컨트롤러의 PlayerState에 있다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory")
	UPDInventoryComponent* GetTargetInventory() const;

	/**
	 * 바닥 아이템 줍기를 서버가 거절했다(슬롯·무게 부족 등). 아이템은 바닥에 그대로 있다.
	 * 이 플레이어의 머신에서만 알린다.
	 */
	UPROPERTY(BlueprintAssignable, Category = "PD|Inventory")
	FPDPickupRejectedSignature OnPickupRejected;

	/** 서버에서 부른다. 줍기를 거절한 이유를 이 플레이어에게 알린다. */
	void NotifyPickupRejected(FGameplayTag ItemId, EPDItemContainerResult Reason);

	/**
	 * 장착칸(0·1)을 골라 그 무기를 손에 든다. 1·2번 키 입력이 부른다. 빈 칸, 이미 든 칸,
	 * 손을 쓸 수 없을 때는 서버가 아무것도 바꾸지 않는다. 결과는 인벤토리 복제로 보인다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Inventory|Equipment")
	void SelectEquipmentSlot(int32 EquipmentSlot);

	/**
	 * 퀵슬롯(0~3 = 3~6번)을 골라 그 종류를 손에 든다. 3~6번 키 입력이 부른다. 빈 칸, 보유량이
	 * 없는 칸, 이미 든 칸, 손을 쓸 수 없을 때는 서버가 아무것도 바꾸지 않는다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Inventory|Quickslot")
	void SelectQuickslot(int32 Quickslot);

	/**
	 * 인벤토리 화면을 열었다. 서버가 진행 중인 시간 행동(재장전, 회복품 사용 등)을 결과 없이
	 * 끝낸다. 화면을 여는 입력이 부른다.
	 */
	UFUNCTION(BlueprintCallable, Category = "PD|Inventory")
	void NotifyInventoryOpened();

	// ── 컨테이너(상자·시체) 열람 세션 ─────────────────────────────

	/**
	 * 서버에서 이 플레이어에게 컨테이너를 연다. 몸이 살아 있고, 손이 닿고, 가려지지 않아야 한다.
	 * 진행 중인 시간 행동은 끝낸다(화면을 여는 것과 같다). 열었으면 true다. 다른 컨테이너를 열어
	 * 두었으면 그것을 닫고 연다.
	 */
	bool ServerOpenContainer(UPDLootContainerComponent* Container);

	/** 열어 둔 컨테이너나 창고를 닫는다. 인벤토리 화면을 닫을 때 부른다. */
	UFUNCTION(BlueprintCallable, Category = "PD|Inventory|Container")
	void CloseContainer();
	/** Inventory owns storage browsing, not the merchant screen beneath it. */
	void CloseInventoryStorage();

	/** 이 플레이어가 열어 둔 컨테이너다. 서버와 이 플레이어의 머신이 안다. 없으면 null이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Container")
	UPDLootContainerComponent* GetOpenedContainer() const { return OpenedContainer; }

	/** 열어 둔 컨테이너나 창고가 바뀌었다(열기·닫기). 이 플레이어의 머신과 서버에서 알린다. */
	UPROPERTY(BlueprintAssignable, Category = "PD|Inventory|Container")
	FPDOpenedContainerChangedSignature OnOpenedContainerChanged;

	/** 이 플레이어의 몸이 이 컨테이너를 쓸 수 있는가. 살아 있고, 손이 닿고, 가려지지 않아야 한다. */
	bool CanAccessContainer(const UPDLootContainerComponent& Container) const;

	/** 정거장 휴지통 탭에서 현재 정거장의 공용함을 연다. */
	void RequestOpenStationTrash();

	// ── 개인 창고 열람 세션 ─────────────────────────────────────

	/**
	 * 서버에서 이 창고지기로 이 플레이어의 창고를 연다. 조건과 닫히는 경우는 컨테이너와 같다. 상자·시체를
	 * 열어 두었으면 그것을 닫고 연다. 열었으면 true다.
	 */
	bool ServerOpenStash(UPDStashAccessComponent* Access);

	/** 창고를 연 창고지기다. 열어 두지 않았으면 null이다. 서버와 이 플레이어의 머신이 안다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Stash")
	UPDStashAccessComponent* GetOpenedStashAccess() const { return OpenedStashAccess; }

	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Stash")
	bool IsStashOpen() const { return OpenedStashAccess != nullptr; }

	/** 이 플레이어의 몸이 이 창고지기로 창고를 쓸 수 있는가. 컨테이너와 같은 조건이다. 인벤토리와 함께 여는 창고는 거리를 보지 않는다. */
	bool CanAccessStash(const UPDStashAccessComponent& Access) const;

	/**
	 * 인벤토리를 열 때 이 월드의 "인벤토리와 함께 열기" 창고를 연다(거점·정거장). 클라이언트는 서버에 요청하고,
	 * 서버는 그 창고가 실제로 이 설정인지 다시 확인한다. 그런 창고가 없으면 아무것도 하지 않는다.
	 */
	void RequestOpenInventoryStash();

	// ── NPC 서비스 이용 세션 ─────────────────────────────────────

	/**
	 * 서버에서 이 플레이어가 서비스 NPC(대장장이 등)를 이용하기 시작한다. 상자·창고를 열어 두었으면 닫는다.
	 * 손이 닿지 않으면 false다. 출격 준비 중에도 대화 창은 열리고, 서비스 요청은 서버가 거절한다. 닫히는 경우는 창고와 같다.
	 */
	bool ServerOpenService(AActor* ServiceActor);

	/** Open an authored station-menu NPC by ID; the server resolves and validates the placed actor. */
	UFUNCTION(BlueprintCallable, Category = "PD|Inventory|Service")
	void RequestOpenStationService(FName NpcId);
	APDServiceNPC* FindStationMenuService(FName NpcId) const;

	/** 이용 중인 서비스 NPC다. 서버와 이 플레이어의 머신이 안다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Service")
	AActor* GetOpenedService() const { return OpenedService; }
	/** Close only the NPC session this screen owns; late close requests cannot close a newer NPC. */
	void CloseService(const AActor* ExpectedService);

	/** Read-only reach, line-of-sight and life-state check for NPC service requests. */
	bool CanAccessService(const AActor& ServiceActor) const;

	/** 서비스 NPC 이용이 시작되거나 끝나면 알린다. 이 플레이어의 화면이 NPC 창을 열고 닫는다. */
	FSimpleMulticastDelegate OnOpenedServiceChanged;

	/**
	 * 정거장에서 출격 준비를 마친 상태다. 이때는 창고와 NPC 서비스를 쓸 수 없고 준비를 취소해야 한다.
	 * 정거장 상태는 모두에게 복제되므로 서버와 이 플레이어의 머신이 같은 답을 낸다.
	 */
	bool IsStationServiceLocked() const;
	static bool IsReadyInStation(const FPDStationSnapshot& Snapshot, const APlayerState* PlayerState);

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 연 뒤에는 손이 닿는 거리에 이만큼 여유를 둔다(cm). 조금 물러나도 바로 닫히지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PD|Inventory|Container", meta = (ClampMin = "0.0", Units = "cm"))
	float ContainerAccessSlack = 75.0f;

private:
	UFUNCTION(Server, Reliable)
	void ServerOpenStationService(FName NpcId);

	UFUNCTION(Server, Reliable)
	void ServerOpenStationTrash();

	UFUNCTION(Server, Reliable)
	void ServerSubmitCommand(int32 RequestId, const FPDInventoryCommand& Command);

	UFUNCTION(Client, Reliable)
	void ClientCommandCompleted(const FPDInventoryCommandResult& Result);

	UFUNCTION(Server, Reliable)
	void ServerSelectEquipmentSlot(int32 EquipmentSlot);

	UFUNCTION(Server, Reliable)
	void ServerSelectQuickslot(int32 Quickslot);

	UFUNCTION(Server, Reliable)
	void ServerNotifyInventoryOpened();

	UFUNCTION(Server, Reliable)
	void ServerCloseContainer();
	UFUNCTION(Server, Reliable)
	void ServerCloseInventoryStorage();
	UFUNCTION(Server, Reliable)
	void ServerCloseService(AActor* ExpectedService);

	UFUNCTION(Server, Reliable)
	void ServerOpenInventoryStash();

	UFUNCTION()
	void OnRep_OpenedService();
	void SetOpenedService(AActor* ServiceActor);
	/** NPC 창을 쓰는 동안 명령을 받는 인벤토리 창고다(정거장·거점). NPC 창이 없거나 그런 창고가 없으면 null이다. */
	UPDStashAccessComponent* FindServiceStash() const;

	/** 인벤토리와 함께 열 창고를 요청했다. 결과가 복제되기 전에 닫아도 닫기 요청을 보내 서버에 열린 채로 남지 않게 한다. */
	bool bInventoryStashRequested = false;

	/** 열기 결과보다 닫기를 먼저 보냈으면 이 시각까지 늦게 온 "창고 열림"으로 화면을 다시 열지 않는다. */
	double IgnoreLateStashOpenUntil = 0.0;

	UFUNCTION()
	void OnRep_OpenedContainer();

	/** 열어 둔 컨테이너와 창고를 모두 닫는다. */
	void CloseContainerAuthority(bool bCloseService = true);
	void SetOpenedContainer(UPDLootContainerComponent* Container);
	void SetOpenedStashAccess(UPDStashAccessComponent* Access);

	/** 컨테이너나 창고를 연 뒤 주기 검사를 건다. */
	void StartAccessCheck();

	/** 열려 있는 동안 서버가 주기적으로 쓸 수 있는지 다시 본다. 못 쓰면 닫는다. */
	void CheckOpenedContainer();

	/** 살아 있고, 대상까지 손이 닿고(연 뒤에는 여유를 더함), AccessLocation이 가려지지 않았는가. */
	bool CanReach(const AActor* Target, const FVector& AccessLocation, bool bAlreadyOpen) const;

	APDCharacterBase* GetBody() const;
	APlayerState* GetViewer() const;

	UPROPERTY(ReplicatedUsing = OnRep_OpenedContainer)
	TObjectPtr<UPDLootContainerComponent> OpenedContainer;

	UPROPERTY(ReplicatedUsing = OnRep_OpenedContainer)
	TObjectPtr<UPDStashAccessComponent> OpenedStashAccess;

	UPROPERTY(ReplicatedUsing = OnRep_OpenedService)
	TObjectPtr<AActor> OpenedService;

	FTimerHandle ContainerCheckTimerHandle;

	/**
	 * Reliable이다. Unreliable은 연결이 바쁘면 버려져, 줍기를 눌렀는데 아무 반응이 없는
	 * 상태가 된다. 줍기 입력 빈도로만 오므로 부담이 없다.
	 */
	UFUNCTION(Client, Reliable)
	void ClientPickupRejected(FGameplayTag ItemId, EPDItemContainerResult Reason);

	/** 서버에서 요청을 처리하고 결과를 요청한 머신에 돌려준다. */
	void HandleCommand(int32 RequestId, const FPDInventoryCommand& Command);

	/**
	 * 손을 쓰는 조작(버리기, 장착칸 조작)을 할 몸이 있는가. 몸이 없거나 손을 쓸 수 없으면
	 * (빈사·사망) 하지 않는다.
	 */
	bool HasUsableBody() const;

	/** 몸 앞 바닥에 아이템을 만든다. Drop 명령의 처리기다. */
	bool DropInFrontOfBody(const FPDItemInstance& Item, const UPDInventoryComponent* Inventory) const;

	/** 요청한 머신이 곧 서버인가(리슨 호스트, 단독 실행). 그러면 RPC 없이 바로 알린다. */
	bool IsRequesterLocal() const;

	int32 LastRequestId = 0;
};
