#pragma once
#include "CoreMinimal.h"
#include "GameplayEffectExecutionCalculation.h"
#include "PDExecCalc_Damage.generated.h"
/**
 * 공용 피해 계산이다. 원피해에 맞은 부위의 방어 등급을 적용한다.
 * 받는 피해 = 원피해 ÷ 2^(방어 등급 − 관통력). 차이가 0 이하이면 원피해다.
 * 머리 명중(Damage.Part.Head)은 헬멧 등급, 그 밖은 조끼 등급을 쓴다.
 */
UCLASS()
class PADO_API UPDExecCalc_Damage : public UGameplayEffectExecutionCalculation
{
	GENERATED_BODY()
public:
	UPDExecCalc_Damage();
	virtual void Execute_Implementation(const FGameplayEffectCustomExecutionParameters& Parameters, FGameplayEffectCustomExecutionOutput& Output) const override;
	/** 방어 등급 공식만 계산한다. 등급과 관통력은 가장 가까운 정수 단계로 본다. */
	static float ApplyArmor(float Damage, float ArmorGrade, float Penetration);
};
