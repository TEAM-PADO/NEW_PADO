#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDAttributeAccessors.h"
#include "PDHealthAttributeSet.generated.h"

class AActor;
struct FGameplayEffectSpec;

/**
 * 피해가 체력에 반영된 한 번이다. 서버에서만 만든다. 샷건은 펠릿마다, 폭발은 대상마다 하나다.
 * 받는 쪽이 필요한 값을 골라 쓰고, 값이 늘면 필드만 더한다.
 */
struct FPDDamageEvent
{
	FPDDamageEvent(const FGameplayEffectSpec& InEffectSpec)
		: EffectSpec(InEffectSpec)
	{
	}

	/** 피해를 준 논리적 주체다. 플레이어면 PlayerState다. */
	AActor* Instigator = nullptr;

	/** 물리적 원인이다. 무기·투사체 같은 아이템이다. */
	AActor* EffectCauser = nullptr;

	const FGameplayEffectSpec& EffectSpec;

	/** 방어구까지 계산한 최종 피해량이다. */
	float Damage = 0.0f;

	float OldHealth = 0.0f;
	float NewHealth = 0.0f;

	/**
	 * 방어구가 피해를 반으로 줄인 횟수다(방어 등급 − 관통력, 0 이상). 피해 계산(UPDExecCalc_Damage)이
	 * 정한다. 방어를 무시하는 피해와 방어 계산을 거치지 않는 피해(낙하)는 0이다.
	 */
	int32 ArmorReductionSteps = 0;

	/** 방어구에 막힌 명중이다. 머리를 맞혔어도 막힘이다. */
	bool WasBlockedByArmor() const { return ArmorReductionSteps > 0; }

	/** 이 피해로 체력이 0이 됐다. 죽은 대상은 피해를 받지 않으므로 대상마다 한 번이다. */
	bool DepletedHealth() const { return OldHealth > 0.0f && NewHealth <= 0.0f; }

	/** 투사체 폭발 피해다(Damage.Type.Explosion). */
	bool IsExplosion() const;

	/** 공격이 정한 맞은 사람의 카메라 흔들림 세기다(Data.Damage.HitShake). 값이 없으면 0이다. */
	float GetHitShakeScale() const;
};

/** 피해가 체력에 반영됐다. 서버에서만 발생한다. */
DECLARE_MULTICAST_DELEGATE_OneParam(FPDHealthDamagedSignature, const FPDDamageEvent& /*Event*/);

/**
 * 체력이다. 플레이어는 PlayerState의 ASC가, 플레이어가 아닌 캐릭터는 자기 ASC가 가진다.
 *
 * 피해는 메타 속성 Damage로 들어오고(UPDGE_Damage), 서버가 체력으로 옮긴다. 체력은
 * 0과 최대 체력 사이로 자른다. 체력이 0이 된 뒤의 처리(빈사, 사망)는 몸의
 * UPDHealthComponent가 정한다. 죽은 대상(State.Dead)은 피해를 받지 않는다.
 */
UCLASS()
class PADO_API UPDHealthAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UPDHealthAttributeSet();

	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool PreGameplayEffectExecute(FGameplayEffectModCallbackData& Data) override;
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(
		const FGameplayAttribute& Attribute,
		float& NewValue) const override;
	virtual void PostAttributeChange(
		const FGameplayAttribute& Attribute,
		float OldValue,
		float NewValue) override;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Health, Category = "PD|Health")
	FGameplayAttributeData Health;
	PD_ATTRIBUTE_ACCESSORS(UPDHealthAttributeSet, Health)

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MaxHealth, Category = "PD|Health")
	FGameplayAttributeData MaxHealth;
	PD_ATTRIBUTE_ACCESSORS(UPDHealthAttributeSet, MaxHealth)

	/** 이번 Effect가 주는 피해량이다. 서버에서 체력으로 옮긴 뒤 0으로 비운다. 복제하지 않는다. */
	UPROPERTY(BlueprintReadOnly, Category = "PD|Health")
	FGameplayAttributeData Damage;
	PD_ATTRIBUTE_ACCESSORS(UPDHealthAttributeSet, Damage)

	/**
	 * 이번 피해에서 방어구가 피해를 반으로 줄인 횟수다. 피해 계산이 Damage보다 먼저 내보내고,
	 * Damage를 체력으로 옮길 때 피해 알림에 담은 뒤 0으로 비운다. 복제하지 않는다.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "PD|Health")
	FGameplayAttributeData ArmorReductionSteps;
	PD_ATTRIBUTE_ACCESSORS(UPDHealthAttributeSet, ArmorReductionSteps)

	/** Attribute Set은 ASC에서 const로 꺼내므로 구독할 수 있게 mutable로 둔다. */
	mutable FPDHealthDamagedSignature OnDamaged;

protected:
	UFUNCTION()
	void OnRep_Health(const FGameplayAttributeData& OldHealth);

	UFUNCTION()
	void OnRep_MaxHealth(const FGameplayAttributeData& OldMaxHealth);

private:
	void ClampAttribute(const FGameplayAttribute& Attribute, float& NewValue) const;
};
