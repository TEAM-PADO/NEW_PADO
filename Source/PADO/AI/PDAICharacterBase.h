#pragma once

#include "CoreMinimal.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PDAICharacterBase.generated.h"

class UPDAbilitySystemComponent;
class UPDHealthAttributeSet;
class UPDMovementAttributeSet;
class UPDCombatAttributeSet;
class UPDInventoryComponent;

/** PlayerState가 없는 AI 캐릭터의 ASC와 Attribute를 소유한다. */
UCLASS(Abstract)
class PADO_API APDAICharacterBase : public APDCharacterBase
{
	GENERATED_BODY()

public:
	APDAICharacterBase(const FObjectInitializer& ObjectInitializer);

	/** 초기 Attribute 복제 알림은 BeginPlay보다 먼저 올 수 있으므로 소유 ASC를 직접 반환한다. */
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	/** 서버가 소지·장착·아이템 사용을 관리한다. 내용물은 다른 플레이어에게 복제하지 않는다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Inventory")
	UPDInventoryComponent* GetInventoryComponent() const { return Inventory; }

	/** 0 keeps normal pawn startup. Placed raid enemies with a threshold wait for the confirmed starting party. */
	UPROPERTY(EditInstanceOnly, Category="Raid|Placement", meta=(ClampMin="0", ClampMax="4"))
	int32 MinimumStartingPlayers = 0;

	virtual void SpawnDefaultController() override;

protected:
	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void InitializeOwnedAbilitySystem();
	void ResolveRaidPlacement(const FGuid& RaidId, int32 StartingPlayers);
	bool bRaidPlacementResolved = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Ability", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDAbilitySystemComponent> OwnedAbilitySystem;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Health", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDHealthAttributeSet> HealthAttributes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Movement", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDMovementAttributeSet> MovementAttributes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDCombatAttributeSet> CombatAttributes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Inventory", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDInventoryComponent> Inventory;
};
