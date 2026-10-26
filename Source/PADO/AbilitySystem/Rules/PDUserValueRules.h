#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "Engine/DataAsset.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "PDUserValueRules.generated.h"

class UAbilitySystemComponent;

UENUM(BlueprintType)
enum class EPDUserValueOp : uint8
{
	Add,
	Subtract
};

/** 어느 값에, 어떤 분류의 아이템일 때, 쓰는 사람의 어떤 속성을 더하거나 빼는가다. */
USTRUCT(BlueprintType)
struct PADO_API FPDUserValueRule
{
	GENERATED_BODY()

	/** 값 이름(Value.*)이다. 값을 쓰는 부품이 이 이름으로 묻는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rule", meta = (Categories = "Value"))
	FGameplayTag Value;

	/** 값을 낸 아이템의 분류 태그 조건이다. 비우면 아이템과 관계없이(아이템이 없는 값 포함) 붙는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rule")
	FGameplayTagRequirements ItemRequirements;

	/** 쓰는 사람의 이 속성 값을 더하거나 뺀다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rule")
	FGameplayAttribute Attribute;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rule")
	EPDUserValueOp Operation = EPDUserValueOp::Add;
};

/**
 * 사용자 값 규칙이다. 회복량·사용 시간·재장전 시간·총기 피해 배율·달리기 소리 반경처럼 "기본값에 쓰는
 * 사람의 속성(연구 등)을 더하거나 뺀" 값을 모두 여기서 계산한다. 값을 쓰는 부품은 자기 값 이름만 알고,
 * 아이템은 자기 분류 태그(ItemTags)만 선언한다. 어떤 분류에 어떤 속성이 붙는지는 이 에셋만 안다.
 * 프로젝트 설정(PADO Gameplay Rules)이 쓸 에셋을 정한다.
 */
UCLASS(BlueprintType)
class PADO_API UPDUserValueRules : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules")
	TArray<FPDUserValueRule> Rules;

	/** 값별 하한이다. 없는 값은 하한이 없다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules", meta = (Categories = "Value"))
	TMap<FGameplayTag, float> Minimums;

	/** BaseValue를 이 규칙으로 보정한다. ItemTags는 값을 낸 아이템의 분류다. User가 없으면 하한만 적용한다. */
	float Apply(FGameplayTag Value, float BaseValue, const FGameplayTagContainer& ItemTags, const UAbilitySystemComponent* User) const;

	/** 프로젝트 설정의 규칙 에셋으로 보정한다. 에셋이 없으면 BaseValue 그대로다. */
	static float Resolve(FGameplayTag Value, float BaseValue, const FGameplayTagContainer& ItemTags, const UAbilitySystemComponent* User);

	/** Source(값을 낸 아이템 액터, 그 컴포넌트, 정의)의 분류 태그로 보정한다. 아이템이 없는 값은 Source가 nullptr다. */
	static float Resolve(FGameplayTag Value, float BaseValue, const UObject* Source, const UAbilitySystemComponent* User);

	/** Source가 IGameplayTagAssetInterface로 내놓는 태그다. 컴포넌트면 그 주인의 태그다. */
	static FGameplayTagContainer GetSourceTags(const UObject* Source);

	/** 프로젝트 설정의 규칙 에셋이다. */
	static const UPDUserValueRules* Get();
};
