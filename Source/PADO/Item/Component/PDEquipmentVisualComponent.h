#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/StreamableManager.h"
#include "GameplayTagContainer.h"
#include "PDEquipmentVisualComponent.generated.h"

class UMeshComponent;
class UPDItemCatalog;
class UPDItemEquipmentVisualTrait;
class UPDLootContainerComponent;
class USceneComponent;
class USkeletalMeshComponent;
struct FPDItemContainer;

/** 몸에 보이는 착용 장비 하나다. */
USTRUCT(BlueprintType)
struct PADO_API FPDWornEquipmentVisual
{
	GENERATED_BODY()

	/** 장착칸 번호다(2 모자, 3 조끼, 4 배낭). */
	UPROPERTY(BlueprintReadOnly, Category = "PD|Equipment")
	int32 Slot = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "PD|Equipment")
	FGameplayTag ItemId;

	/** 서버만 쓴다. 시체로 옮겨진 뒤 이 아이템이 아직 시체에 있는지 본다. 보이는 모습과 무관해 복제하지 않는다. */
	UPROPERTY(NotReplicated)
	FGuid InstanceId;

	bool operator==(const FPDWornEquipmentVisual& Other) const
	{
		return Slot == Other.Slot && ItemId == Other.ItemId && InstanceId == Other.InstanceId;
	}
};

/** 이 머신이 장착칸 하나에 만든 메시다. 메시를 불러오는 동안에는 Mesh가 비어 있다. */
USTRUCT()
struct FPDSpawnedEquipmentVisual
{
	GENERATED_BODY()

	int32 Slot = INDEX_NONE;
	FGameplayTag ItemId;

	UPROPERTY()
	TObjectPtr<UMeshComponent> Mesh;

	TSharedPtr<FStreamableHandle> LoadHandle;
};

/**
 * 몸에 착용 장비(모자·조끼·배낭)의 메시를 보인다. 모든 PADO 몸에 붙는다.
 *
 * 인벤토리는 소유한 플레이어에게만 복제되므로, 다른 플레이어가 볼 착용 목록은 여기서 따로 모두에게
 * 복제한다. 서버가 장착칸이 바뀔 때(ServerShowEquipment) 목록을 정하고, 각 머신은 목록을 받으면
 * 아이템의 Equipment Visual Trait으로 메시를 만들어 보이는 몸에 붙인다. 목록이 복제 값이라 늦게
 * 들어온 플레이어도 지금 모습을 받는다. 무기 칸은 손의 액터로 보이므로 목록에 넣지 않는다.
 *
 * 몸이 시체가 되면(ServerFollowCorpse) 그때 입던 장비를 시체 보관함에 남아 있는 동안만 보인다.
 * 루팅해서 꺼내면 그 장비가 사라진다. 시체가 된 뒤에는 인벤토리 변경을 따르지 않는다.
 *
 * 보이는 몸은 Health의 래그돌 메시(애니메이션 원본과 다른 MetaHuman Body 등)이고, 지정하지 않았으면
 * 캐릭터 메시다. 시체가 래그돌로 굴러도 몸에 붙어 따라간다.
 *
 * 장비가 Trait의 HiddenBodyComponents로 가리는 몸 컴포넌트(헬멧 아래의 머리카락 등)는 메시가 붙어
 * 있는 동안 끈다. 각 머신이 같은 착용 목록으로 판단하므로 따로 복제하지 않는다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDEquipmentVisualComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDEquipmentVisualComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 지금 몸에 보일 착용 장비다. 장착칸 순이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Equipment")
	TArray<FPDWornEquipmentVisual> GetWornItems() const { return WornItems; }

	/** 이 머신이 이 장착칸에 붙인 메시다. 외형이 없거나 아직 불러오는 중이면 null이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Equipment")
	UMeshComponent* GetVisualMesh(int32 Slot) const;

	/** 서버에서, 살아 있는 몸의 착용 목록을 장착칸에 맞춘다. 인벤토리가 부른다. 시체가 된 뒤에는 무시한다. */
	void ServerShowEquipment(const FPDItemContainer& Equipment);

	/**
	 * 서버에서, 몸이 시체가 됐다. 지금 입은 장비는 이 보관함에 남아 있는 동안만 보이고, 이후 인벤토리
	 * 변경은 무시한다. 소지품을 시체로 옮기기 전에 부르고, 옮긴 뒤 ServerSyncWithCorpse를 부른다.
	 */
	void ServerFollowCorpse(UPDLootContainerComponent& Corpse);

	/** 서버에서, 시체 보관함에 없는 착용 장비를 목록에서 뺀다. 보관함이 바뀔 때마다 불린다. */
	UFUNCTION()
	void ServerSyncWithCorpse();

	/** 서버에서 시체를 따르는 중인가. */
	bool IsFollowingCorpse() const { return CorpseContainer.IsValid(); }

	/** 카탈로그를 직접 지정한다. 게임 인스턴스가 없는 자동화 테스트용이다. */
	void SetCatalogOverride(UPDItemCatalog* InCatalog) { CatalogOverride = InCatalog; }
	const UPDItemCatalog* GetCatalog() const;

private:
	UPROPERTY(ReplicatedUsing = OnRep_WornItems)
	TArray<FPDWornEquipmentVisual> WornItems;

	/** 이 머신이 만든 메시다. 복제하지 않는다. */
	UPROPERTY(Transient)
	TArray<FPDSpawnedEquipmentVisual> SpawnedVisuals;

	/** 착용 장비가 가려서 이 머신이 끈 몸 컴포넌트다. 다른 이유로 이미 꺼져 있던 것은 들어가지 않는다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> HiddenBodyComponents;

	/** 서버에서 따르는 시체 보관함이다. 시체가 되기 전에는 비어 있다. */
	TWeakObjectPtr<UPDLootContainerComponent> CorpseContainer;

	UPROPERTY(Transient)
	TObjectPtr<UPDItemCatalog> CatalogOverride;

	UFUNCTION()
	void OnRep_WornItems();

	bool HasServerAuthority() const;

	/** 서버에서 목록을 바꾸고 이 머신의 메시를 맞춘다. */
	void SetWornItems(TArray<FPDWornEquipmentVisual>&& NewItems);

	/** 이 머신의 메시를 목록에 맞춘다. 몸이나 카탈로그가 아직 없으면 BeginPlay에서 다시 한다. */
	void ApplyWornItems();

	/** 메시가 붙은 장비가 가리는 몸 컴포넌트를 끄고, 더는 가리지 않는 것을 되돌린다. */
	void UpdateHiddenBodyComponents();

	void HandleMeshLoaded(int32 Slot, FGameplayTag ItemId);
	void CreateMesh(FPDSpawnedEquipmentVisual& Visual, const UPDItemEquipmentVisualTrait& Trait, USkeletalMeshComponent& Body);
	void DestroyMesh(FPDSpawnedEquipmentVisual& Visual);
	const UPDItemEquipmentVisualTrait* FindVisualTrait(FGameplayTag ItemId) const;

	/** 장비를 붙일 보이는 몸이다. 없으면 null이다. */
	USkeletalMeshComponent* FindBodyMesh() const;
};
