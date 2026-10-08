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
 * 컴포넌트는 열 수 있는 자리와 거리만 정한다. 창고지기 NPC가 생기면 그 NPC에 붙인다.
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

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PD|Inventory|Stash")
	FText DisplayName;
};
