#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayAbilitySpecHandle.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PADO/Item/Interface/PDReloadableItem.h"
#include "PADO/Item/Struct/PDItemInstance.h"
#include "PDWorldItemActor.generated.h"

class APDCharacterBase;
class UMeshComponent;
class USceneComponent;
class USkeletalMeshComponent;
class USphereComponent;
class UStaticMeshComponent;
class UPDAbilitySourceComponent;
class UPDHeldItemComponent;
class UPDInventoryComponent;
class UPDItemDefinition;
class UPDWeaponMagazineComponent;

UENUM(BlueprintType)
enum class EPDWorldItemState : uint8
{
	World,
	Held
};

/** State와 Holder를 한 복제 단위로 유지한다. */
USTRUCT(BlueprintType)
struct PADO_API FPDWorldItemRuntimeState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PD|Item")
	EPDWorldItemState State = EPDWorldItemState::World;

	UPROPERTY(BlueprintReadOnly, Category = "PD|Item")
	TObjectPtr<AActor> Holder;

	UPROPERTY(BlueprintReadOnly, Category = "PD|Item")
	FVector_NetQuantize100 DropLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "PD|Item")
	FRotator DropRotation = FRotator::ZeroRotator;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FPDWorldItemStateChangedSignature,
	EPDWorldItemState,
	NewState,
	AActor*,
	NewHolder);

/**
 * 바닥에 놓이거나 손에 들린 아이템이다. 손에 들면 Ability Source가 된다.
 *
 * 아이템 인스턴스(ID, 종류, 수량, 장전 탄)를 갖고 있어 바닥, 손, 장착칸, 인벤토리를 오가도
 * 같은 아이템으로 이어진다. 플레이어가 주우면 무기는 빈 장착칸(손이 비어 있으면 바로 손)으로,
 * 장착칸이 차 있거나 무기가 아니면 인벤토리로 간다.
 */
UCLASS(Blueprintable)
class PADO_API APDWorldItemActor
	: public AActor
	, public IPDReloadableItem
	, public IPDInteractable
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	APDWorldItemActor();

	/** 정의의 분류 태그(ItemTags)를 내놓는다. */
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

	virtual void OnConstruction(const FTransform& Transform) override;

	/**
	 * 상호작용 주체가 지금 이 아이템을 주울 수 있는지다. 손에 들 수 있거나 담을
	 * 인벤토리가 있으면 true다. 인벤토리에 다 들어가는지는 서버가 주울 때 판단한다.
	 */
	virtual bool CanInteract_Implementation(
		const FPDInteractionContextStruct& Context) const override;

	/**
	 * 상호작용 주체가 이 아이템을 줍는다. 서버에서만 불린다.
	 * 플레이어: 무기는 빈 장착칸에 넣고, 손이 비어 있으면 그 무기를 바로 든다. 장착칸이 차 있거나
	 * 무기가 아니면 인벤토리에 묶음 전체를 담는다. 다 담지 못하면 바닥에 그대로 두고 이유를 알린다.
	 * 인벤토리가 없는 몸(AI 등): 손이 비어 있을 때 무기만 손에 든다.
	 */
	virtual bool Interact_Implementation(
		const FPDInteractionContextStruct& Context) override;

	/**
	 * 아이템 인스턴스로 바닥 아이템을 만든다. 인벤토리에서 버린 아이템처럼 ID, 수량,
	 * 장전 탄을 그대로 잇는다. 서버에서 지면에 맞춰 만든다. 실패하면 null이고 아무것도 남기지 않는다.
	 */
	static APDWorldItemActor* SpawnFromInstance(
		UWorld* World,
		TSubclassOf<APDWorldItemActor> ItemClass,
		const UPDItemDefinition* Definition,
		const FPDItemInstance& Instance,
		const FTransform& Transform);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(
		FDataValidationContext& Context) const override;
#endif

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Item")
	virtual bool InitializeItem(UPDItemDefinition* NewDefinition);
	virtual bool TryStartReload_Implementation(AActor* RequestingHolder, FGameplayTag AmmoItemId) override;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	bool CanBePickedUp() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	virtual bool IsUsable() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	EPDWorldItemState GetItemState() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	AActor* GetHolder() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	UPDItemDefinition* GetItemDefinition() const;

	/**
	 * 이 액터가 어느 플레이어의 장착 무기로 손에 들려 있는지 정한다. 서버 전용이다. 정해져 있는
	 * 동안 탄창 변화를 장착칸에 바로 적고, 손을 떠나면 그 인벤토리에 알린다. null이면 푼다.
	 */
	void SetEquippedInventory(UPDInventoryComponent* Inventory);

	/** 이 인벤토리의 장착 무기로 손에 들려 있는가. */
	bool IsEquippedBy(const UPDInventoryComponent* Inventory) const;

	/**
	 * 이 액터가 어느 플레이어의 퀵슬롯 아이템으로 손에 들려 있는지 정한다. 서버 전용이다.
	 * 퀵슬롯 아이템은 인벤토리에 그대로 있고 이 액터는 보여 주기용이다. 바닥에 내려놓지 않고,
	 * 손을 떠나면(없어지면) 그 인벤토리에 알린다. null이면 푼다.
	 */
	void SetQuickslotInventory(UPDInventoryComponent* Inventory);

	/** 이 인벤토리의 퀵슬롯 아이템으로 손에 들려 있는가. */
	bool IsQuickslotItemOf(const UPDInventoryComponent* Inventory) const;

	/** 퀵슬롯 아이템으로 손에 들려 있는가(서버). 이런 액터는 바닥에 내려놓지 않는다. */
	bool IsQuickslotItem() const { return QuickslotInventory.IsValid(); }

	/**
	 * 이 아이템의 인스턴스다. 장전 탄은 서버와 든 사람의 머신에서는 탄창의 지금 값이고,
	 * 다른 머신에서는 바닥에 놓일 때 서버가 적어 둔 값이다(바닥에서는 바뀌지 않는다).
	 */
	UFUNCTION(BlueprintPure, Category = "PD|Item")
	FPDItemInstance GetItemInstance() const;
	const FGuid& GetItemInstanceId() const { return ItemInstance.InstanceId; }

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	UMeshComponent* GetItemMesh() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item")
	UPDAbilitySourceComponent* GetAbilitySourceComponent() const;

	UFUNCTION(BlueprintPure, Category = "PD|Item|Magazine")
	UPDWeaponMagazineComponent* GetMagazineComponent() const;

	UPROPERTY(BlueprintAssignable, Category = "PD|Item")
	FPDWorldItemStateChangedSignature OnItemStateChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void HandleRuntimeItemStateChanged(
		EPDWorldItemState NewState,
		AActor* NewHolder);

	UFUNCTION()
	void OnRep_RuntimeState();

	UFUNCTION()
	void OnRep_ItemDefinition();

	/**
	 * 파생 Blueprint의 Class Defaults에서 기본 아이템을 정하고,
	 * 레벨에 배치한 인스턴스에서 필요하면 덮어쓴다.
	 */
	UPROPERTY(
		EditAnywhere,
		BlueprintReadOnly,
		ReplicatedUsing = OnRep_ItemDefinition,
		Category = "PD|Item",
		meta = (ExposeOnSpawn = true))
	TObjectPtr<UPDItemDefinition> ItemDefinition;

	/**
	 * 레벨에 배치하거나 Definition으로 초기화할 때의 수량이다. 최대 스택을 넘으면
	 * 최대 스택으로 줄인다. 인벤토리에서 버린 아이템은 버린 수량을 쓴다.
	 */
	UPROPERTY(
		EditAnywhere,
		BlueprintReadOnly,
		Category = "PD|Item",
		meta = (ExposeOnSpawn = true, ClampMin = "1"))
	int32 InitialQuantity = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item")
	TObjectPtr<USphereComponent> ItemCollision;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item")
	TObjectPtr<UStaticMeshComponent> StaticItemMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item")
	TObjectPtr<USkeletalMeshComponent> SkeletalItemMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item|Action")
	TObjectPtr<UPDAbilitySourceComponent> AbilitySourceComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Item|Magazine")
	TObjectPtr<UPDWeaponMagazineComponent> MagazineComponent;

private:
	friend class UPDHeldItemComponent;

	bool EnterHeldState(
		AActor* NewHolder,
		USceneComponent* AttachParent,
		FName AttachSocket);
	/** bLeavingWorld는 액터가 없어지면서 손을 떠나는 경우다. 바닥에 놓이는 것과 구분한다. */
	bool ExitHeldState(
		const FTransform& DropTransform,
		const FVector& DropImpulse,
		bool bLeavingWorld = false);
	bool PressUse(FGameplayAbilitySpecHandle& OutPressedHandle);
	bool ReleaseUse(FGameplayAbilitySpecHandle PressedHandle);
	bool ActivateUseWithTarget(AActor* TargetActor);
	bool RefreshDefinition(FString* OutError = nullptr);

	/** 인스턴스가 없거나 지금 Definition의 종류가 아니면 새 ID로 만든다. 서버 전용이다. */
	void EnsureItemInstance();

	/** 저장된 인스턴스로 수량과 탄창을 맞춘다. 종류나 수량이 맞지 않으면 거부한다. */
	bool ApplyInstance(const FPDItemInstance& Instance);

	/**
	 * 탄창 탄 수는 든 사람에게만 복제된다. 바닥에 놓일 때 서버가 지금 값을 인스턴스에
	 * 적어 두어 다른 머신도 바닥 무기의 장전 탄을 알게 한다.
	 */
	void RecordLoadedAmmo();

	/** 이 머신이 탄창의 실시간 탄 수를 받는가(서버, 또는 이 머신의 플레이어가 들고 있을 때). */
	bool HasLiveMagazineState() const;

	/** 주울 때 손으로 가는 아이템인가. 지금은 무기만 손에 든다. */
	bool ShouldHoldOnPickUp() const;

	/**
	 * 플레이어가 줍는다. 무기는 장착칸 규칙, 그 밖에는 인벤토리에 묶음 전체를 담는다.
	 * 손에 들지 않았으면 바닥에서 없앤다. 담지 못하면 이유를 알린다.
	 */
	bool PickUpIntoInventory(APDCharacterBase& Picker, UPDInventoryComponent& Inventory, UPDHeldItemComponent& Hand);

	/** 장착 무기로 손에 들린 동안 탄창 변화를 장착칸에 적는다. */
	UFUNCTION()
	void HandleMagazineChanged(int32 CurrentMagazineAmmo, int32 MagazineCapacity);

	void AlignGripToAttachmentSocket();
	void RefreshReplicatedAttachment();
	void ApplyStatePresentation();
	/** 서버가 지면에 놓고 최종 위치·회전을 복제한다. 지면이 없으면 요청 위치를 유지한다. */
	void PlaceOnGround(const AActor* IgnoredActor = nullptr);
	void BroadcastStateChanged();

	UPROPERTY(ReplicatedUsing = OnRep_RuntimeState)
	FPDWorldItemRuntimeState RuntimeState;

	/**
	 * ID, 종류, 수량, 바닥에 놓일 때의 장전 탄을 모두에게 복제한다(바닥 표시용).
	 * 실시간 장전 탄은 탄창 컴포넌트가 갖고, GetItemInstance가 꺼낼 때 채운다.
	 */
	UPROPERTY(Replicated)
	FPDItemInstance ItemInstance;

	/** 이 무기를 장착칸에 갖고 손에 든 플레이어의 인벤토리다. 서버에서만 쓴다. */
	TWeakObjectPtr<UPDInventoryComponent> EquippedInventory;

	/** 이 액터를 퀵슬롯 아이템으로 손에 든 플레이어의 인벤토리다. 서버에서만 쓴다. */
	TWeakObjectPtr<UPDInventoryComponent> QuickslotInventory;

	EPDWorldItemState LastObservedState = EPDWorldItemState::World;
	bool bHasObservedState = false;
	bool bDefinitionValid = false;
};
