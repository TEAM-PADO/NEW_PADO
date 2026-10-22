#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "PADO/AbilitySystem/Ability/PDGA_ActionRuntimeBase.h"
#include "PDGA_Action.generated.h"

class UPDAbilityTask_PlayActionMontage;

/**
 * Press 한 번에 OnExecute를 최대 한 번 실행하는 ServerOnly Action이다.
 * 몽타주가 없으면 즉시 실행하고, 있으면 자기 몽타주의 첫 Event 또는 TraceWindow를 받는다.
 */
UCLASS(Blueprintable, meta = (DisplayName = "PDGA_Action"))
class PADO_API UPDGA_Action : public UPDGA_ActionRuntimeBase
{
	GENERATED_BODY()

public:
	UPDGA_Action();

	UFUNCTION()
	void HandleExecuteEvent(FGameplayEventData Payload);

	UFUNCTION()
	void HandleMontageCompleted();

	UFUNCTION()
	void HandleMontageInterrupted();

protected:
	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;
	virtual void InputReleased(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override;

	virtual bool CanActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr,
		const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual bool TryBeginExecutionWindow() override;
	virtual bool ShouldDeferActionExecutionStart() const override;
	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled) override;

private:
	void BeginExecutionSequence();
	/** 이 행동이 ASC에 붙인 루즈 태그를 켜고 끈다. 같은 태그를 두 번 붙이거나 떼지 않는다. */
	void SetActionTag(const FGameplayTag& Tag, bool& bTagged, bool bOn);

	/** 시작부터 실행 시점(몽타주 알림·입력 해제)까지 State.Action.Preparing을 붙인다. */
	bool bPreparingTagged = false;
	/** 조준이 필요한 행동은 시작부터 끝까지 State.Action.AimHeld를 붙인다. */
	bool bAimHeldTagged = false;
	bool bExecuteAttempted = false;
	bool bWaitingForInputRelease = false;
	double ChargeStartTimeSeconds = 0.0;

};
