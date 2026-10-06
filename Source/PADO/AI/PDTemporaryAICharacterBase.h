#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "PDTemporaryAICharacterBase.generated.h"

/** GAS와 Health 구현이 합류하기 전 AI 행동을 시험하기 위한 임시 상태. */
UENUM(BlueprintType)
enum class EPDTemporaryLifeState : uint8
{
	Alive,
	Downed,
	Dead
};

/** 탐지·StateTree 테스트용 최소 공통 캐릭터. 피해 계산이나 ASC를 소유하지 않는다. */
UCLASS()
class PADO_API APDTemporaryAICharacterBase : public ACharacter
{
	GENERATED_BODY()

public:
	APDTemporaryAICharacterBase();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category="AI Test|Temporary Health")
	bool IsAlive() const { return LifeState == EPDTemporaryLifeState::Alive; }

	UFUNCTION(BlueprintPure, Category="AI Test|Temporary Health")
	bool IsDead() const { return LifeState == EPDTemporaryLifeState::Dead; }

	UFUNCTION(BlueprintPure, Category="AI Test|Temporary Health")
	EPDTemporaryLifeState GetTemporaryLifeState() const { return LifeState; }

	/** 서버에서만 변경한다. 테스트 상태 전환용이며 실제 GAS 피해 처리가 아니다. */
	UFUNCTION(BlueprintCallable, Category="AI Test|Temporary Health")
	void SetTemporaryLifeState(EPDTemporaryLifeState NewState);

private:
	UPROPERTY(Replicated, VisibleInstanceOnly, Category="AI Test|Temporary Health")
	EPDTemporaryLifeState LifeState = EPDTemporaryLifeState::Alive;
};
