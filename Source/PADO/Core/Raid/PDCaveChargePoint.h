#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interaction/Interface/PDInteractable.h"
#include "PDCaveChargePoint.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class APlayerState;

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
	FName GetTargetId() const { return TargetId; }
	bool IsInstalled() const { return bInstalled; }
	bool ShouldShowOnMap(const APlayerState* Player) const;
	static bool HasPendingQuest(const APlayerState* Player);
	static bool HasChargeItem(const APlayerState* Player);
	static const FName QuestId;

private:
	UFUNCTION()
	void OnRep_Installed();

	UPROPERTY(VisibleAnywhere, Category = "Cave Charge")
	TObjectPtr<UBoxComponent> InteractionBox;

	UPROPERTY(VisibleAnywhere, Category = "Cave Charge")
	TObjectPtr<UStaticMeshComponent> InstalledChargeMesh;

	UPROPERTY(EditInstanceOnly, Category = "Cave Charge")
	FName TargetId;

	UPROPERTY(EditInstanceOnly, Category = "Cave Charge")
	FText EntranceName;

	UPROPERTY(ReplicatedUsing = OnRep_Installed)
	bool bInstalled = false;
};
