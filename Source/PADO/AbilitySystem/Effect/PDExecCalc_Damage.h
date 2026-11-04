#pragma once
#include "CoreMinimal.h"
#include "GameplayEffectExecutionCalculation.h"
#include "PDExecCalc_Damage.generated.h"
class UAbilitySystemComponent;
/**
 * 공용 피해 계산이다. 원피해에 맞은 부위의 방어 등급을 적용한다.
 * 받는 피해 = 원피해 ÷ 2^(방어 등급 − 관통력). 차이가 0 이하이면 원피해다.
 * 머리 명중(Damage.Part.Head)은 헬멧 등급, 그 밖은 조끼 등급을 쓴다.
 * 반으로 줄인 횟수(ArmorReductionSteps)도 함께 내보내 피해 알림이 "방어구에 막힘"을 알 수 있게 한다.
 */
UCLASS()
class PADO_API UPDExecCalc_Damage : public UGameplayEffectExecutionCalculation
{
	GENERATED_BODY()
public:
	UPDExecCalc_Damage();
	virtual void Execute_Implementation(const FGameplayEffectCustomExecutionParameters& Parameters, FGameplayEffectCustomExecutionOutput& Output) const override;
	/** 방어구가 피해를 반으로 줄이는 횟수다(등급 − 관통력, 0 이상). 등급과 관통력은 가장 가까운 정수 단계로 본다. */
	static int32 GetArmorReductionSteps(float ArmorGrade, float Penetration);
	/**
	 * 대상의 현재 등급으로 같은 횟수를 구한다. 피해 계산 밖에서 막힘을 미리 알 때 쓴다.
	 * 등급은 모든 머신에 복제되므로 연출도 부를 수 있다. 전투 속성이 없는 대상은 0이다.
	 */
	static int32 GetArmorReductionSteps(const UAbilitySystemComponent& Target, bool bHeadHit, float Penetration);
	/** 맞은 부위의 방어 등급이다. 머리는 헬멧, 그 밖은 조끼다. */
	static float SelectArmorGrade(bool bHeadHit, float HeadGrade, float BodyGrade);
	/** 방어 등급 공식만 계산한다. */
	static float ApplyArmor(float Damage, float ArmorGrade, float Penetration);
};
