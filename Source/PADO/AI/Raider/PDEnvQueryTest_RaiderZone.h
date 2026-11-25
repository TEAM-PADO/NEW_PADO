// 포함 기능
// - 약탈자 엄폐 EQS 필터: 질의한 약탈자가 속한 구역 안의 후보만 남긴다(구역 밖으로 엄폐하러 나가지 않게)
// - 에디터 도구: 원거리 적 엄폐 EQS 복사본에 이 필터를 붙인다(CreateRaiderAssets.py에서 사용)
#pragma once

#include "CoreMinimal.h"
#include "EnvironmentQuery/EnvQueryTest.h"
#include "PDEnvQueryTest_RaiderZone.generated.h"

class UEnvQuery;

UCLASS(meta=(DisplayName="PD Raider Zone"))
class PADO_API UPDEnvQueryTest_RaiderZone : public UEnvQueryTest
{
	GENERATED_BODY()

public:
	UPDEnvQueryTest_RaiderZone();

	/** 에디터: Query의 모든 선택지에 이 필터가 없으면 붙인다. 붙였으면 true. EQS 그래프 편집기에서 다시 저장하면 빠질 수 있다. */
	UFUNCTION(BlueprintCallable, Category="PADO|Raider|Editor")
	static bool AddToQuery(UEnvQuery* Query);

	virtual void RunTest(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;

protected:
	/** 구역 가장자리에서 이만큼 안쪽까지만 허용한다(음수면 바깥으로 여유). */
	UPROPERTY(EditDefaultsOnly, Category="Filter", meta=(Units="cm"))
	float EdgeInset = 100.0f;
};
