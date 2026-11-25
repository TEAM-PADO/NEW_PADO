#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/Interface/PDInteractable.h"
#include "PDCaveChargePoint.generated.h"

class UBoxComponent;

/** One shared installation position for the current Carcass raid. */
UCLASS()
class PADO_API APDCaveChargePoint : public AActor, public IPDInteractable
{
	GENERATED_BODY()

public:
	APDCaveChargePoint();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool CanInteract_Implementation(const FPDInteractionContextStruct& Context) const override;
	virtual bool Interact_Implementation(const FPDInteractionContextStruct& Context) override;
	FText GetEntranceName() const { return EntranceName; }

private:
	UPROPERTY(VisibleAnywhere, Category = "Cave Charge")
	TObjectPtr<UBoxComponent> InteractionBox;

	UPROPERTY(EditInstanceOnly, Category = "Cave Charge")
	FName TargetId;

	UPROPERTY(EditInstanceOnly, Category = "Cave Charge")
	FText EntranceName;

	UPROPERTY(Replicated)
	bool bInstalled = false;
};
