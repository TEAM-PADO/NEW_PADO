#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PDCharacterAbilityData.generated.h"

class UPDAbilityDefinition;
class UTexture2D;

/**
 * 캐릭터 하나의 고유 능력이다.
 *
 * 캐릭터 BP가 이 에셋을 참조하고, 몸의 능력 소스 컴포넌트가 Ability를 받아 PlayerState의 ASC에
 * 부여한다. 능력 수치는 기획상 시험값이라 자주 고친다. 메타휴먼 캐릭터 BP를 열지 않고 고치도록
 * 몸과 따로 둔다. 시간·배율 같은 수치는 Ability 한 곳에 두고 UI도 같은 값을 읽는다.
 */
UCLASS(BlueprintType)
class PADO_API UPDCharacterAbilityData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(
		FDataValidationContext& Context) const override;
#endif

	bool Validate(FString& OutError) const;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Display")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Display", meta = (MultiLine = true))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Display")
	TSoftObjectPtr<UTexture2D> Icon;

	/** 실행 방식·쿨다운·결과를 담은 능력 정의다. 아이템의 Use Action과 같은 형식이다. */
	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category = "Ability")
	TObjectPtr<UPDAbilityDefinition> Ability;
};
