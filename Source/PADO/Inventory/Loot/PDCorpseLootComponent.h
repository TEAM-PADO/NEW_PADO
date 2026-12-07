#pragma once

#include "CoreMinimal.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PADO/Inventory/Loot/PDLootContainerComponent.h"
#include "PDCorpseLootComponent.generated.h"

class USceneComponent;
class USoundAttenuation;
class USoundBase;
class USphereComponent;

/**
 * 몸에 붙는 시체 보관함이다. 죽으면(ServerBecomeCorpse) 상호작용 대상이 되고, 상자와 같은 화면·규칙으로
 * 연다. 여는 데 시간은 들지 않고, 아이템 정체는 상자처럼 플레이어마다 하나씩 확인한다.
 *
 * - 플레이어 몸(APDCharacterBase)에는 기본으로 붙어 있다. 죽으면 인벤토리와 장착칸이 손의 무기까지
 *   모두 여기로 옮겨진다.
 * - 플레이어가 아닌 몸(주민 등)은 이 컴포넌트를 붙이고 루트 테이블을 정한 뒤, 죽을 때 서버에서
 *   ServerBecomeCorpse를 부른다. 테이블은 그때 굴린다.
 * - 맵에 처음부터 놓는 시체는 bStartAsCorpse를 켠다.
 *
 * 래그돌 몸은 상호작용 탐색(Visibility)에 걸리지 않으므로, 시체가 되면 각 머신이 몸 메시의 뼈에 붙는
 * 탐색용 구를 만든다. 구는 Visibility에만 겹치고 다른 판정(총알, 이동, 카메라)에는 영향이 없다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDCorpseLootComponent : public UPDLootContainerComponent, public IPDInteractable
{
	GENERATED_BODY()

public:
	UPDCorpseLootComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

	/** 탐색용 구가 있으면 구의 위치(몸 메시의 뼈)다. 래그돌은 죽은 자리에서 굴러갈 수 있다. */
	virtual FVector GetAccessLocation() const override;

	/** 시체인가. 시체가 되기 전에는 상호작용 대상이 아니다. */
	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	bool IsCorpse() const { return bCorpse; }

	/**
	 * 서버에서 이 몸을 시체로 만든다. 루트 테이블이 있으면 굴려 담는다. 이미 시체면 아무것도 하지 않고
	 * false다. 플레이어 몸은 사망 처리가 부른다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PD|Loot")
	bool ServerBecomeCorpse();

	/** 이 시체를 뒤질 수 있는가. 끄면 시체는 되지만 상호작용 대상이 아니고, 손에 든 무기도 떨어뜨리지 않는다. */
	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	bool IsLootable() const { return bLootable; }

	/** 죽을 때 소지품(인벤토리·손의 무기)을 시체에 옮기는가. 끄면 시체에는 LootTable에서 굴린 것만 남는다. */
	bool KeepsBelongings() const { return bKeepBelongings; }

protected:
	/** 배치한 개체마다 끌 수 있다. 튜토리얼처럼 쓸 수 없는 전리품을 남기면 안 되는 적에 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot|Corpse")
	bool bLootable = true;

	/** 배치한 개체마다 끌 수 있다. 끄면 쓰던 무기·탄약은 사라지고 LootTable 보상만 남는다(예: 튜토리얼 정문 센트리의 코어 5개). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot|Corpse")
	bool bKeepBelongings = true;

	/** 맵에 처음부터 시체로 놓는다. 시작할 때 서버가 시체로 만든다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot|Corpse")
	bool bStartAsCorpse = false;

	/** 탐색용 구가 따라갈 몸 메시의 뼈다. 없는 뼈면 메시에 붙는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot|Corpse")
	FName InteractionBoneName = TEXT("pelvis");

	/** 탐색용 구의 반지름이다. 손 닿는 거리는 이 구 표면이나 몸의 충돌체 중 가까운 쪽까지 잰다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Loot|Corpse", meta = (ClampMin = "1.0", Units = "cm"))
	float InteractionRadius = 40.0f;

	/** 시체를 열어 뒤지기 시작할 때 시체 위치에서 낸다. 주변 사람도 듣는다. 비우면 소리가 없다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Loot|Corpse|Sound")
	TObjectPtr<USoundBase> SearchSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Loot|Corpse|Sound", meta = (ClampMin = "0.0", Units = "s"))
	float SearchSoundCooldown = 2.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Loot|Corpse|Sound", meta = (ClampMin = "0.0", Units = "cm"))
	float SearchSoundInnerRadius = 200.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Loot|Corpse|Sound", meta = (ClampMin = "1.0", Units = "cm"))
	float SearchSoundFalloffDistance = 1500.0f;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Corpse)
	bool bCorpse = false;

	/** 각 머신이 따로 만드는 탐색용 구다. 복제하지 않는다. */
	UPROPERTY(Transient)
	TObjectPtr<USphereComponent> InteractionVolume;

	UFUNCTION()
	void OnRep_Corpse();

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlaySearchSound(FVector_NetQuantize Location);
	float NextSearchSoundTime = 0.0f;
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> SearchSoundAttenuation;

	/** Health의 래그돌 몸을 우선한다. 그 밖에는 캐릭터 메시, 첫 스켈레탈 메시, 루트 순이다. */
	USceneComponent* FindBodyMesh() const;
	void EnsureInteractionVolume();
};
