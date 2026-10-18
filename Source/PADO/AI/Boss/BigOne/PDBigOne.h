// 포함 기능
// - 기존 보스 공통 기반의 체력·피해 참여·사망 처리 상속
// - BigOne 전용 AIController 연결
// - 레벨에 배치한 활동 구역 참조와 중앙 복귀 위치
// - 첫 유효 피격 기상과 복귀 중 피격 시 전투 재개
// - 전방 부채꼴 공격의 방향 고정·예고·범위와 벽 검사·피해·재사용 대기
// - 공격 상태 복제와 BP 예고 표시 이벤트
#pragma once

#include "CoreMinimal.h"
#include "PADO/AI/Boss/PDBossCharacterBase.h"
#include "PADO/AI/Boss/BigOne/Struct/PDBigOneAttackState.h"
#include "PDBigOne.generated.h"

class APDBossArena;
struct FGameplayEffectSpec;

UCLASS()
class PADO_API APDBigOne : public APDBossCharacterBase
{
	GENERATED_BODY()

public:
	explicit APDBigOne(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Arena")
	bool IsInsideArena(const FVector& Location) const;

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Arena")
	FVector GetHomeLocation() const { return HomeLocation; }

	float GetHomeAcceptanceRadius() const { return HomeAcceptanceRadius; }

	/** 서버에서 현재 표적으로 시작할 수 있는 공격이 있는지 확인한다. 보이는 활동 가능 표적인지는 호출자가 확인한다. */
	bool CanStartAttack(const AActor* Target) const;

	/** 서버에서 공격 패턴을 고르고 방향을 고정한 뒤 예고를 시작한다. 시작하지 못하면 false. */
	bool StartAttack(AActor* Target);

	/** 예고·실행이 진행 중이다. 회복 시간은 포함하지 않는다. */
	bool IsAttacking() const { return AttackState.Pattern != EPDBigOneAttackPattern::None; }

	/** 마지막으로 끝난 공격의 회복 시간. StateTree가 공격 종료 후 기다린다. */
	float GetLastAttackRecoverySeconds() const { return LastAttackRecoverySeconds; }

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Attack")
	const FPDBigOneAttackState& GetAttackState() const { return AttackState; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	/** 사망·레이드 종료·중앙 도착 초기화 때 공격·예고·재사용 대기를 정리한다. */
	virtual void StopBossActions_Implementation() override;

	/** 서버와 클라이언트에서 호출된다. Pattern이 None이 아니면 예고를 표시하고, None이면 제거한다. */
	UFUNCTION(BlueprintImplementableEvent, Category="PADO|Boss|Attack")
	void BP_AttackStateChanged(const FPDBigOneAttackState& NewState);

	/** 레벨에 배치한 활동 구역을 보스 인스턴스마다 지정한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="PADO|Boss|Arena")
	TObjectPtr<APDBossArena> Arena;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Arena", meta=(ClampMin="10.0"))
	float HomeAcceptanceRadius = 150.0f;

	/** 보스 캡슐 표면부터 플레이어 캡슐 표면까지의 수평 사거리. 예고 표시도 이 값을 사용한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeRange = 800.0f;
	/** 고정 방향 기준 전체 각도. 예고 표시도 이 값을 사용한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0", ClampMax="360.0"))
	float ConeAngleDegrees = 100.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeDamage = 25.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeTelegraphSeconds = 1.2f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeRecoverySeconds = 2.0f;
	/** 실행 시작부터 계산한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Attack|Cone", meta=(ClampMin="0.0"))
	float ConeCooldownSeconds = 4.0f;

private:
	void HandleDamaged(AActor* DamageInstigator, AActor* EffectCauser,
		const FGameplayEffectSpec& EffectSpec, float Damage, float OldHealth, float NewHealth);
	bool IsWithinConeRange(const AActor* Target) const;
	void ExecuteCone();
	void ApplyConeDamage();
	bool HasClearLine(const AActor* Target, const TArray<AActor*>& IgnoredActors) const;
	void FinishAttack(float RecoverySeconds);
	void SetAttackState(EPDBigOneAttackPattern Pattern, const FVector& LockedDirection);
	UFUNCTION()
	void OnRep_AttackState();

	UPROPERTY(ReplicatedUsing=OnRep_AttackState, VisibleInstanceOnly, Category="PADO|Boss|Attack")
	FPDBigOneAttackState AttackState;

	FVector HomeLocation = FVector::ZeroVector;
	FDelegateHandle DamagedHandle;
	FTimerHandle AttackTimer;
	float NextConeTime = 0.0f;
	float LastAttackRecoverySeconds = 0.0f;
};
