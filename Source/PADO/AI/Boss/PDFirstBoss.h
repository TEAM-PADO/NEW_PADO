// 포함 기능
// - 첫 피격 기상·표적 판단·접근·수색·중앙 복귀
// - 부채꼴·돌진·도약의 목표 고정, 예고·실행·회복·재사용 대기
// - 공격별 BP 히트박스 호출과 애니메이션·예고 표시용 상태 복제
// - 레벨에 배치한 보스 활동 구역 참조
// - 판단·추격 중 표적 주시와 공격 중 방향 고정
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "PDFirstBoss.generated.h"

class APDBossAttackHitbox;
class APDBossArena;
class APDFirstBossAIController;
struct FGameplayEffectSpec;

UENUM(BlueprintType)
enum class EPDFirstBossAction : uint8
{
	Sleeping,
	Waking,
	Deciding,
	Moving,
	Telegraphing,
	Attacking,
	Recovering,
	Returning,
	Dead
};

UENUM(BlueprintType)
enum class EPDFirstBossAttack : uint8
{
	None,
	Cone,
	Charge,
	Leap
};

USTRUCT(BlueprintType)
struct FPDFirstBossActionSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) EPDFirstBossAction Action = EPDFirstBossAction::Sleeping;
	UPROPERTY(BlueprintReadOnly) EPDFirstBossAttack Attack = EPDFirstBossAttack::None;
	UPROPERTY(BlueprintReadOnly) FVector LockedGoal = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) FVector LockedDirection = FVector::ForwardVector;
};

UCLASS()
class PADO_API APDFirstBoss : public APDBossCharacterBase
{
	GENERATED_BODY()

public:
	explicit APDFirstBoss(const FObjectInitializer& ObjectInitializer);
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category="PADO|Boss|Arena")
	bool IsInsideArena(const FVector& Location) const;
	virtual bool IsInsideArena_Implementation(const FVector& Location) const;

	UFUNCTION(BlueprintPure, Category="PADO|Boss")
	const FPDFirstBossActionSnapshot& GetActionSnapshot() const { return ActionSnapshot; }

protected:
	virtual void BeginPlay() override;
	virtual void StopBossActions_Implementation() override;

	/** 서버와 클라이언트에서 호출된다. BP가 몽타주와 지속 예고 표시를 관리한다. */
	UFUNCTION(BlueprintImplementableEvent, Category="PADO|Boss|Presentation")
	void BP_ActionChanged(const FPDFirstBossActionSnapshot& Snapshot);

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hitbox")
	TSubclassOf<APDBossAttackHitbox> ConeHitboxClass;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hitbox")
	TSubclassOf<APDBossAttackHitbox> ChargeHitboxClass;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hitbox")
	TSubclassOf<APDBossAttackHitbox> LeapHitboxClass;

	/** 레벨에 배치한 활동 구역을 보스 인스턴스마다 지정한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="PADO|Boss|Arena")
	TObjectPtr<APDBossArena> Arena;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Arena", meta=(ClampMin="10.0"))
	float HomeAcceptanceRadius = 150.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Movement", meta=(ClampMin="100.0"))
	float ChargeSpeed = 1200.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Movement", meta=(ClampMin="0.0"))
	float LeapArcHeight = 400.0f;

private:
	void HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser,
		const FGameplayEffectSpec& EffectSpec, float Damage, float OldHealth, float NewHealth);
	void FinishWake();
	void UpdateDecision();
	void UpdateFacing(float DeltaSeconds, const APDFirstBossAIController& AI);
	void BeginReturn();
	void UpdateReturn();
	bool StartAttack(EPDFirstBossAttack Pattern, const FVector& Goal);
	void ExecuteAttack();
	void UpdateCharge(float DeltaSeconds);
	void UpdateLeap(float DeltaSeconds);
	void FinishAttack(bool bMovementFailed);
	void FinishSuccessfulAttack();
	void FinishRecovery();
	bool IsAttackReady(EPDFirstBossAttack Pattern) const;
	bool IsMovementBlocked(const FVector& Start, const FVector& End) const;
	bool HasClearMovementPath(const FVector& Goal, bool bCheckLanding) const;
	APDBossAttackHitbox* SpawnHitbox(EPDFirstBossAttack Pattern, const FVector& Location);
	void ClearHitbox();
	void SetAction(EPDFirstBossAction NewAction, EPDFirstBossAttack Pattern = EPDFirstBossAttack::None);
	UFUNCTION()
	void OnRep_ActionSnapshot();

	UPROPERTY(ReplicatedUsing=OnRep_ActionSnapshot, VisibleInstanceOnly, Category="PADO|Boss")
	FPDFirstBossActionSnapshot ActionSnapshot;
	UPROPERTY(Transient)
	TObjectPtr<APDBossAttackHitbox> ActiveHitbox;
	FVector HomeLocation = FVector::ZeroVector;
	FVector AttackStartLocation = FVector::ZeroVector;
	FVector LastMoveGoal = FVector::ZeroVector;
	float FlightElapsed = 0.0f;
	float NoActivePlayerSeconds = 0.0f;
	float ArenaCheckAccumulator = 0.0f;
	bool bHasActivePlayerInArena = false;
	float NextDecisionTime = 0.0f;
	float NextMoveRequestTime = 0.0f;
	float NextConeTime = 0.0f;
	float NextChargeTime = 0.0f;
	float NextLeapTime = 0.0f;
	float NextChargePathCheckTime = 0.0f;
	float NextLeapPathCheckTime = 0.0f;
	FTimerHandle ActionTimer;
};
