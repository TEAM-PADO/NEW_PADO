#pragma once

#include "CoreMinimal.h"
#include "ActiveGameplayEffectHandle.h"
#include "PADO/AbilitySystem/Ability/PDGA_ActionRuntimeBase.h"
#include "PDGA_TimedAction.generated.h"

class UAnimMontage;

class UPDTimedActionDefinition;
class UPDAbilitySystemComponent;

/**
 * 한 번 누르면 Definition의 시간 동안 진행하고, 끝까지 가면 결과를 내는 ServerOnly Action이다.
 *
 * 시작할 때, 진행 중 일정 간격으로, 완료 직전에 같은 조건(CanContinue)을 본다. 사용자가
 * 손을 쓸 수 없거나 땅에서 떨어지면, 이벤트로 받은 대상이 사라지거나 거리 밖이면, 필수 Fragment의
 * 실행 조건이 깨지면 결과 없이 끝난다. 입력을 떼거나 다시 눌러도 영향이 없다.
 *
 * 진행 중에는 시간 행동 GE로 `State.TimedAction`을 붙인다. 같은 태그로 다른 시간 행동의
 * 시작을 막고, 진행 막대가 그 GE의 남은 시간을 읽는다.
 */
UCLASS(meta = (DisplayName = "PDGA_TimedAction"))
class PADO_API UPDGA_TimedAction : public UPDGA_ActionRuntimeBase
{
	GENERATED_BODY()

public:
	UPDGA_TimedAction();

protected:
	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled) override;

	/**
	 * 완료 처리 중에는 취소를 받지 않는다. 마지막 아이템을 쓰면 손의 아이템이 사라지며
	 * 이 Ability가 회수되는데, 그 회수가 정상 완료를 취소로 바꾸지 않게 한다.
	 */
	virtual bool CanBeCanceled() const override;

	virtual bool TryBeginExecutionWindow() override;

	/** 조건을 본 뒤에 실행을 시작하므로 활성화만으로는 시작하지 않는다. */
	virtual bool ShouldDeferActionExecutionStart() const override { return true; }

private:
	void BeginTargetProgress(const UPDTimedActionDefinition& Definition, float Duration);
	void EndTargetProgress();
	TMap<TWeakObjectPtr<UPDAbilitySystemComponent>, FGuid> TargetProgress;
	void HandleCheckInterval();
	void HandleDurationElapsed();

	/** 지금 행동을 이어 갈 수 있는가. 시작·진행·완료가 같은 판정을 쓴다. */
	bool CanContinue(FString& OutReason) const;
	/** 사용자가 땅에 서 있는가. 점프·낙하·등반이면 false다. 캐릭터가 아니면 막지 않는다. */
	bool IsSourceOnGround() const;

	/** Hook의 필수 Fragment가 이 대상에서 실행 조건을 만족하는가. Hook이 없으면 true다. */
	bool PassesRequiredFragments(
		FGameplayTag HookTag,
		UAbilitySystemComponent* TargetAbilitySystem,
		AActor* TargetActor,
		FString& OutReason) const;

	void StopTimers();
	void Interrupt(const FString& Reason);

	/**
	 * Definition의 사용 동작 몽타주를 사용 시간에 맞춰 튼다. 서버 전용 행동이라 ASC 몽타주 복제로는
	 * 소유 클라이언트에 보이지 않으므로, 캐릭터의 지속 애니메이션 상태로 모든 화면에 전한다.
	 */
	void BeginUseMontage(const UPDTimedActionDefinition& Definition, float Duration);
	/** 이번 사용의 동작 몽타주다. 다른 사람에게 쓰면 OtherTargetMontage(있으면), 아니면 ActionMontage다. */
	UAnimMontage* ResolveUseMontage(const UPDTimedActionDefinition& Definition) const;
	/** 전신 슬롯(이름에 FullBody) 몽타주인가. 그렇다면 조준·손 IK를 끄고 사용자를 멈춘다. */
	static bool IsFullBodyMontage(const UAnimMontage* Montage);
	/** 중간에 끊겼으면 몽타주를 멈춘다. 끝까지 갔으면 제 길이로 끝나게 둔다. */
	void EndUseMontage(bool bInterrupted);
	/** Definition의 시작 소리를 낸다. 몽타주의 PD Use Sound 시각에 맞춰 타이머로 부른다. */
	void PlayStartSound();

	FTimerHandle CheckTimerHandle;
	FTimerHandle DurationTimerHandle;
	FTimerHandle StartSoundTimerHandle;
	FActiveGameplayEffectHandle TimedStateHandle;

	/** 이벤트로 대상을 받고 시작했는가. 그 대상이 사라지면 자신으로 바꾸지 않고 끝낸다. */
	bool bHasActivationTarget = false;

	/** 사용자가 아닌 다른 사람에게 쓰는 중인가. 시작할 때 정한다. 전신 동작을 쓰고 사용자를 멈춘다. */
	bool bTargetsOther = false;

	/** 사용 동작 몽타주의 캐릭터 애니메이션 토큰이다. 0이면 틀지 않았다. */
	int32 UseMontageToken = 0;

	/** 시작 소리를 냈는가. 중간에 끊기면 멈추는 데 쓴다. */
	bool bStartSoundPlaying = false;
};
