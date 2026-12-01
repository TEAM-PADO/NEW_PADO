#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/Raid/Struct/PDRaidResultPresentation.h"
#include "PDRaidResultSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDRaidResultPresentationChanged, const FPDRaidResultPresentation&, Result);

/** 맵 이동 뒤에도 결과 UI가 같은 서버 확정 결과를 조회하도록 소유 클라이언트에 보관합니다. */
UCLASS()
class PADO_API UPDRaidResultSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	/** 같은 RaidId의 첫 확정 자료는 보존하며, 새 RaidId만 이전 결과를 교체합니다. */
	void PublishConfirmedResult(const FPDRaidResultPresentation& Result);

	UFUNCTION(BlueprintPure, Category = "PADO|Raid|Result")
	bool GetLatestResult(FPDRaidResultPresentation& OutResult) const;
	void SetOutcomePreview(const FPDRaidResultPresentation& Result);
	void GetOutcomeResult(const FGuid& RaidId, FPDRaidResultPresentation& OutResult) const;

	/** 실제 새 레이드가 시작되면 지난 레이드 결과가 다음 결과 화면에 보이지 않게 정리합니다. */
	void ClearForNewRaid(const FGuid& NewRaidId);

	/** 새 결과를 알립니다. 이전 결과가 정리되면 유효하지 않은 RaidId를 전달합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Raid|Result")
	FPDRaidResultPresentationChanged OnRaidResultChanged;

private:
	UPROPERTY(Transient)
	FPDRaidResultPresentation LatestResult;
	UPROPERTY(Transient)
	FPDRaidResultPresentation OutcomePreview;

	bool bHasLatestResult = false;
};
