#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "PADO/AbilitySystem/Attribute/PDAttributeAccessors.h"
#include "PDMovementAttributeSet.generated.h"

/**
 * 이동 속도의 외부 효과 계층이다.
 *
 * 슬로우와 헤이스트처럼 남이 걸어 주는 효과만 여기에 붙는다.
 * 걷기·질주·조준처럼 본인 입력이 만드는 속도는
 * UTPSCharacterMovementComponent가 이동 예측과 함께 처리한다.
 * MoveSpeed는 DefaultMoveSpeed에 대한 비율로 그 속도들에 곱해진다.
 */
UCLASS()
class PADO_API UPDMovementAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UPDMovementAttributeSet();

	/** 외부 효과가 없을 때의 MoveSpeed다. 무브먼트에는 이 값에 대한 비율로 전달한다. */
	static constexpr float DefaultMoveSpeed = 500.0f;

	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PreAttributeChange(
		const FGameplayAttribute& Attribute,
		float& NewValue) override;
	virtual void PreAttributeBaseChange(
		const FGameplayAttribute& Attribute,
		float& NewValue) const override;

	/** 외부 효과를 반영한 이동 속도다. DefaultMoveSpeed면 효과가 없다. */
	UPROPERTY(
		BlueprintReadOnly,
		ReplicatedUsing = OnRep_MoveSpeed,
		Category = "PD|Movement")
	FGameplayAttributeData MoveSpeed;
	PD_ATTRIBUTE_ACCESSORS(UPDMovementAttributeSet, MoveSpeed)

	/**
	 * 조준하지 않을 때만 곱하는 이동 속도 배율이다. 1이면 효과가 없다.
	 * 조준 여부는 무브먼트가 이동 예측과 함께 알고 있으므로, 여기서는 배율만 들고 있고
	 * 곱할지는 무브먼트가 정한다.
	 */
	UPROPERTY(
		BlueprintReadOnly,
		ReplicatedUsing = OnRep_UnaimedMoveSpeedScale,
		Category = "PD|Movement")
	FGameplayAttributeData UnaimedMoveSpeedScale;
	PD_ATTRIBUTE_ACCESSORS(UPDMovementAttributeSet, UnaimedMoveSpeedScale)

protected:
	UFUNCTION()
	void OnRep_MoveSpeed(const FGameplayAttributeData& OldMoveSpeed);

	UFUNCTION()
	void OnRep_UnaimedMoveSpeedScale(const FGameplayAttributeData& OldScale);
};
