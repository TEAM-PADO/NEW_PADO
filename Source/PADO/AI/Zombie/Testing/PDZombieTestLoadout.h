// 포함 기능
// - 좀비 시험 맵 전용: 접속한 플레이어마다 장전한 시험 무기와 예비탄을 한 번 지급하고 무기를 손에 든다
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "PDZombieTestLoadout.generated.h"

class UPDInventoryComponent;

UCLASS()
class PADO_API APDZombieTestLoadout : public AActor
{
	GENERATED_BODY()

public:
	APDZombieTestLoadout();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 첫 무기칸에 넣고 손에 들 무기. 탄창을 가득 채워 준다. */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Test", meta=(Categories="Item.Id.Weapon"))
	FGameplayTag WeaponItemId;
	/** 가방에 넣을 예비탄(발). 탄종은 무기의 기본 탄이다. */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Test", meta=(ClampMin="0"))
	int32 ReserveAmmo = 120;
	/** 두 번째 무기칸(2번 키)에 넣을 무기. 비우면 샷건(소음 집계·산탄 시험용). */
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Test", meta=(Categories="Item.Id.Weapon"))
	FGameplayTag SecondaryWeaponItemId;
	UPROPERTY(EditAnywhere, Category="PADO|Zombie|Test", meta=(ClampMin="0"))
	int32 SecondaryReserveAmmo = 24;

private:
	/** 아직 받지 않은 플레이어에게 지급한다. 몸이 늦게 생기므로 짧은 간격으로 확인한다. */
	void GiveToNewPlayers();
	bool GiveLoadout(UPDInventoryComponent& Inventory) const;
	/** 비어 있는 무기칸에 장전한 무기를 넣고 기본 탄을 가방에 넣는다. */
	bool GiveWeapon(UPDInventoryComponent& Inventory, FGameplayTag WeaponId, int32 Slot, int32 Reserve) const;

	FTimerHandle PollTimer;
	TArray<TWeakObjectPtr<UPDInventoryComponent>> Supplied;
};
