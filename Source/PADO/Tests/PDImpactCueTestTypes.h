#pragma once
#include "CoreMinimal.h"
#include "PADO/AbilitySystem/Fragment/PDActionFragment.h"
#include "PDImpactCueTestTypes.generated.h"

/** 연출 실행 문맥의 방어구 막힘 판정을 기록한다. */
UCLASS(NotBlueprintable, HideDropdown)
class UPDImpactRecordTestFragment : public UPDActionFragment
{
	GENERATED_BODY()
public:
	virtual bool IsPresentationOnly() const override { return true; }
	virtual bool Execute(const FPDActionExecutionContext& Context) const override
	{
		BlockedResults.Add(Context.bArmorBlocked);
		return true;
	}

	mutable TArray<bool> BlockedResults;
};
