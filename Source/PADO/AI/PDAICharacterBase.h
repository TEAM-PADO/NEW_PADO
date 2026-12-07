#pragma once

#include "CoreMinimal.h"
#include "PADO/Character/PDCharacterBase.h"
#include "PDAICharacterBase.generated.h"

class UPDAbilitySystemComponent;
class UPDHealthAttributeSet;
class UPDMovementAttributeSet;
class UPDCombatAttributeSet;
class UPDInventoryComponent;
class APlayerState;
struct FPDDamageEvent;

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

	/** DT_QuestTargets row for one specific placed enemy (bPlacedActorOnly). None counts only by class. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Quest")
	FName QuestTargetId;

	virtual void SpawnDefaultController() override;

	/** 피해 주체(PlayerState, 플레이어 폰, 플레이어가 소유한 투사체)에서 플레이어를 찾는다. AI·환경이면 nullptr. */
	static APlayerState* ResolveInstigatingPlayer(AActor* DamageInstigator, AActor* DamageCauser);

	/** 서버 전용. 플레이어가 이 적에게 실제로 준 피해를 기록한다. 피해 이벤트가 호출하며 테스트도 직접 부른다. */
	void RecordPlayerDamage(AActor* DamageInstigator, AActor* DamageCauser, float AppliedDamage);

	/** 서버 전용. 마지막으로 피해를 준 플레이어다. 다른 적이나 환경이 막타를 쳤을 때 처치 집계를 받는다. */
	APlayerState* GetLastPlayerAttacker() const { return LastPlayerAttacker.Get(); }

	/** 서버 전용. 피해를 준 적이 있는 플레이어 전원이다. 처치 퀘스트 크레딧을 함께 받는다. */
	void GetPlayerDamageContributors(TArray<APlayerState*>& OutPlayers) const;
	/** 이 적이 지금 그 플레이어를 인식하고 싸우는 중인지. 서버가 0.25초마다 정해 복제하므로 클라이언트 HUD 표식 색에 쓴다. */
	bool IsEngagedWith(const AActor* Player) const { return Player && EngagedPlayers.Contains(Player); }
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
protected:
	/** 서버 전용. 이 적이 인식한 플레이어 폰을 모은다. 기본은 컨트롤러의 위협 기억(확정·추정)과 각 컨트롤러의 현재 표적이다. */
	virtual void GatherEngagedPlayers(TArray<AActor*>& OutPlayers) const;
	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void InitializeOwnedAbilitySystem();
	void RefreshEngagedPlayers();
	FTimerHandle EngagedPlayersTimer;
	UPROPERTY(Replicated) TArray<TObjectPtr<AActor>> EngagedPlayers;
	void ResolveRaidPlacement(const FGuid& RaidId, int32 StartingPlayers);
	bool bRaidPlacementResolved = false;

	void HandleCreditDamage(const FPDDamageEvent& Event);
	FDelegateHandle CreditDamagedHandle;
	TMap<TWeakObjectPtr<APlayerState>, float> PlayerDamage;
	TWeakObjectPtr<APlayerState> LastPlayerAttacker;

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
