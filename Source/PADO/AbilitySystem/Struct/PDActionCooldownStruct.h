#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PDActionCooldownStruct.generated.h"

/**
 * Action 하나의 재사용 대기시간이다.
 *
 * 몽타주나 Channel 수명주기가 발사 간격을 만들어 주지 않는 Action은 이 데이터가 없으면
 * 입력을 연타하는 만큼 실행된다. 쿨다운은 Definition이 소유하고 GA는 검사와 적용만 한다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDActionCooldownStruct
{
	GENERATED_BODY()

	/**
	 * 이 Action이 점유하는 쿨다운 슬롯이다.
	 * 같은 태그를 쓰는 Action끼리는 쿨다운을 공유한다.
	 */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Cooldown",
		meta = (Categories = "Cooldown"))
	FGameplayTag CooldownTag;

	/** 0이면 쿨다운을 쓰지 않는다. */
	UPROPERTY(
		EditDefaultsOnly,
		BlueprintReadOnly,
		Category = "Cooldown",
		meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0", Units = "s"))
	float Duration = 0.0f;

	/**
	 * 서버도 쿨다운을 확인해 아직 남았으면 요청을 거부한다.
	 *
	 * 기본은 조종하는 머신만 확인한다. 발사 간격처럼 짧은 쿨다운을 서버가 다시 막으면
	 * 지연만큼 정상 요청이 거부되기 때문이다. 캐릭터 능력처럼 기획이 서버 기준 쿨다운과
	 * 중복 요청 방지를 요구하는 Action만 켠다. 지연 때문에 막히지 않도록 남은 시간이 아주
	 * 짧으면 끝난 것으로 본다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cooldown")
	bool bEnforceOnServer = false;

	bool IsEnabled() const;
	bool Validate(FString& OutError) const;
};
