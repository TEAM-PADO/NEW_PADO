#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PADO/Interaction/Interface/PDInteractable.h"
#include "PDLootBoxActor.generated.h"

class UPDLootContainerComponent;
class UStaticMeshComponent;

/**
 * 맵에 놓는 파밍 상자다. 상호작용하면 바로 열리고, 인벤토리 화면에 상자 컬럼이 함께 뜬다.
 *
 * 내용물은 LootContainer의 루트 테이블이 시작할 때 굴린다. 상자마다 다른 테이블과 칸 수를
 * 디테일 패널에서 정한다. 아이템 정체는 연 플레이어마다 따로 하나씩 확인된다.
 */
UCLASS(Blueprintable)
class PADO_API APDLootBoxActor : public AActor, public IPDInteractable
{
	GENERATED_BODY()

public:
	APDLootBoxActor();

	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;

	UFUNCTION(BlueprintPure, Category = "PD|Loot")
	UPDLootContainerComponent* GetLootContainer() const { return LootContainer; }

	UStaticMeshComponent* GetBoxMesh() const { return BoxMesh; }

	/** 상자 종류다(Tools, Cabinet, Ammo, Supplies, Medical, Safe). 맵 총량을 나눌 때 이 종류를 선호하는 물품이 먼저 담긴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PD|Loot")
	FName LootKind;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Loot")
	TObjectPtr<UStaticMeshComponent> BoxMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PD|Loot")
	TObjectPtr<UPDLootContainerComponent> LootContainer;
};
