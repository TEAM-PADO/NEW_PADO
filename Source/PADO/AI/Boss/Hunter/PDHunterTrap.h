// 포함 기능
// - 사냥꾼이 던지는 덫. 비행 → 착지 → 활성화 대기 1.5초 → 활성 → 발동(속박 최대 2초) → 제거
// - 표시 메시(기본 Cube, BP에서 교체)와 판정 충돌(비행·총격 겸용 Body, 발동 Trigger) 분리
// - 자체 ASC와 체력 60. 기존 총격 → 대상 ASC → 피해 GE 경로로 피해를 받고 체력 0이면 파괴
// - 속박: 기존 UPDGE_MoveSpeedMultiplier를 배율 0으로 적용하고 State.Rooted를 부여. 걷기 속도만 제한한다.
//   점프·Traversal 차단은 플레이어·Traversal 담당자가 State.Rooted를 검사해야 한다(미연결).
// - 해제 후 State.RootProtected 3초. 모든 덫이 발동 전에 확인한다.
#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Actor.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "NativeGameplayTags.h"
#include "PADO/Character/Enum/PDLifeState.h"
#include "PDHunterTrap.generated.h"

class APDCharacterBase;
class UBoxComponent;
class UPDAbilitySystemComponent;
class UPDCombatAttributeSet;
class UPDHealthAttributeSet;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;
struct FPDDamageEvent;

/** 덫에 속박된 동안. 플레이어·Traversal 담당자가 점프·Traversal 차단에 쓸 계약 태그다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_Rooted);
/** 속박 해제 후 재속박 보호. 같은 덫뿐 아니라 모든 덫이 발동 전에 확인한다. */
PADO_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_PD_State_RootProtected);

/** 재속박 보호 GE. 지속 시간은 적용하는 덫이 정하고 태그는 Spec의 DynamicGrantedTags로 준다. */
UCLASS()
class PADO_API UPDGE_HunterTrapProtection : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UPDGE_HunterTrapProtection();
};

UENUM(BlueprintType)
enum class EPDHunterTrapState : uint8
{
	/** 손에서 놓여 날아가는 중. */
	Flying,
	/** 착지 후 활성화를 기다림. 발동하지 않는다. */
	Arming,
	/** 압력판 활성. 반경 안의 플레이어 1명에게 발동한다. */
	Armed,
	/** 플레이어를 붙잡음. 속박이 끝나면 덫을 제거한다. */
	Triggered
};

UCLASS(Blueprintable)
class PADO_API APDHunterTrap : public AActor, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	APDHunterTrap();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	/** 서버. 생성 직후 한 번 호출해 비행을 시작한다. */
	void Launch(const FVector& Velocity);

	/** 지금 붙잡고 있는 플레이어. 속박이 끝나면 덫이 제거되므로 덫이 유효하고 이 값이 같으면 같은 속박이다. */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Trap")
	APDCharacterBase* GetCapturedPlayer() const { return CapturedPlayer; }

	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Trap")
	EPDHunterTrapState GetTrapState() const { return State; }

	/** 현재 상태에 들어간 서버 시각(GameState 서버 시각 기준). 펼침·점멸 연출의 시작점이다. */
	UFUNCTION(BlueprintPure, Category="PADO|Boss|Hunter|Trap")
	float GetStateServerTime() const { return StateServerTime; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 서버와 클라이언트에서 상태가 바뀔 때 호출된다. 비행·착지·펼침·점멸·발동 연출을 BP에서 연결한다. */
	UFUNCTION(BlueprintImplementableEvent, Category="PADO|Boss|Hunter|Trap")
	void BP_TrapStateChanged(EPDHunterTrapState NewState);

	/** 비행 충돌과 총격 판정을 겸한다. Pawn 객체 유형이라 기존 총격 대상 판정을 통과하고, 플레이어 이동은 막지 않는다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UBoxComponent> Body;
	/** 표시 전용. 충돌이 없으므로 BP에서 메시만 바꿔도 판정은 그대로다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UStaticMeshComponent> Mesh;
	/** 압력판 반경. 활성화된 서버 덫만 겹침 이벤트를 켠다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<USphereComponent> Trigger;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UProjectileMovementComponent> Movement;
	UPROPERTY(VisibleAnywhere, Category="PADO|Boss|Hunter|Trap")
	TObjectPtr<UPDAbilitySystemComponent> AbilitySystem;
	UPROPERTY()
	TObjectPtr<UPDHealthAttributeSet> HealthAttributes;
	/** 피해 계산이 대상의 방어 등급을 읽는다. 등급 0. */
	UPROPERTY()
	TObjectPtr<UPDCombatAttributeSet> CombatAttributes;

	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="1.0"))
	float MaxHealth = 60.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float ArmSeconds = 1.5f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float RootSeconds = 2.0f;
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", Units="s"))
	float ProtectionSeconds = 3.0f;
	/** 이 시간 안에 바닥에 닿지 못하면 착지 불가로 보고 제거한다. 시험값. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.1", Units="s"))
	float MaxFlightSeconds = 3.0f;
	/** 충돌면 법선의 Z가 이 값 이상이면 바닥으로 본다. 벽·천장에 닿으면 착지 불가로 제거한다. */
	UPROPERTY(EditDefaultsOnly, Category="PADO|Boss|Hunter|Trap", meta=(ClampMin="0.0", ClampMax="1.0"))
	float FloorNormalZ = 0.7f;

private:
	void SetState(EPDHunterTrapState NewState);
	UFUNCTION()
	void OnRep_State();
	UFUNCTION()
	void HandleProjectileStop(const FHitResult& Hit);
	void Arm();
	UFUNCTION()
	void HandleTriggerOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);
	/** 압력판 위의 발동 가능한 플레이어 중 중심에 가장 가까운 1명을 붙잡는다. */
	void TryTrigger();
	void Capture(APDCharacterBase& Player, UAbilitySystemComponent& PlayerAbilitySystem);
	/** 속박 효과를 이 덫의 핸들로만 지우고 보호를 준다. 여러 번 불려도 한 번만 처리한다. */
	void ReleaseCapture(bool bApplyProtection);
	void HandleDamaged(const FPDDamageEvent& Event);
	UFUNCTION()
	void HandleCapturedLifeStateChanged(EPDLifeState PreviousState, EPDLifeState NewState);
	UFUNCTION()
	void HandleCapturedDestroyed(AActor* DestroyedActor);
	UFUNCTION()
	void HandleCapturedControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
	void Expire();

	UPROPERTY(ReplicatedUsing=OnRep_State)
	EPDHunterTrapState State = EPDHunterTrapState::Flying;
	UPROPERTY(Replicated)
	float StateServerTime = 0.0f;
	UPROPERTY(Replicated)
	TObjectPtr<APDCharacterBase> CapturedPlayer;

	TWeakObjectPtr<UAbilitySystemComponent> CapturedAbilitySystem;
	FActiveGameplayEffectHandle RootHandle;
	/** 비행 제한·활성화 대기·속박 시간 중 현재 상태의 하나만 쓴다. */
	FTimerHandle StateTimer;
	FDelegateHandle DamagedHandle;
#if WITH_DEV_AUTOMATION_TESTS
	// 시험은 덫 효과 없이 붙잡은 플레이어만 바꿔 덫 반응 순서·해제를 확인한다.
	friend class FPDHunterTargetPriorityTest;
	friend class FPDHunterTrapThrowTest;
	friend class FPDHunterTrapShotTest;
#endif
};
