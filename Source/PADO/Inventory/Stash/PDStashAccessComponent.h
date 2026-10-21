#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PDStashAccessComponent.generated.h"

/**
 * 개인 창고를 여는 자리다(창고지기). 어느 액터에든 붙인다. 상호작용하면 그 플레이어의 창고가 열리고,
 * 인벤토리 화면에 창고 컬럼이 함께 뜬다.
 *
 * 창고 내용은 각 플레이어의 개인 물품 상태(`UPDInventoryComponent`)에 있고 본인에게만 복제된다. 이
 * 컴포넌트는 접근만 관리한다. 캠프의 기본 접근점은 PDStationGameState가 소유하며 NPC 배치가 필요 없다.
 */
UCLASS(ClassGroup = (PD), meta = (BlueprintSpawnableComponent))
class PADO_API UPDStashAccessComponent : public UActorComponent, public IPDInteractable
{
	GENERATED_BODY()

public:
	UPDStashAccessComponent();

	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

	/** 화면의 창고 컬럼 제목이다. */
	UFUNCTION(BlueprintPure, Category = "PD|Inventory|Stash")
	FText GetDisplayName() const { return DisplayName; }

	/** 서버가 가림을 볼 때 겨누는 지점이다. 주인 액터 위치다. */
	FVector GetAccessLocation() const;

	/** 인벤토리(Tab)를 열면 거리와 관계없이 이 창고가 함께 열린다. 캠프의 기본 접근점에서 켠다. */
	bool IsOpenWithInventory() const { return bOpenWithInventory; }
	void SetOpenWithInventory(bool bInOpenWithInventory) { bOpenWithInventory = bInOpenWithInventory; }

	/** 이 월드에서 인벤토리와 함께 열리는 창고다. 없으면(레이드 등) null이다. */
	static UPDStashAccessComponent* FindInventoryStash(const UWorld* World);

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Inventory|Stash")
	FText DisplayName;

	/** 켜면 인벤토리를 열 때 맵 어디서나 함께 열린다(타르코프식 거점·정거장). 끄면 다가가서 상호작용해야 열린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Inventory|Stash")
	bool bOpenWithInventory = false;
};
