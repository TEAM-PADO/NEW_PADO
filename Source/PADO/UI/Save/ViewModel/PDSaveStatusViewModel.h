// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "UI/Save/Enum/PDSaveStatus.h"
#include "NPC/Service/Enum/PDServiceFileSaveState.h"
#include "PDSaveStatusViewModel.generated.h"

class UPDProfileSubsystem;
struct FPDProfileSaveResult;

/** 개인 저장 결과를 화면용 상태로 바꾼다. 저장 자체와 재시도 횟수는 코어가 정한다. */
UCLASS()
class PADO_API UPDSaveStatusViewModel : public UPDViewModelBase
{
	GENERATED_BODY()

public:
	/** "저장됨"을 보여 주는 시간(초)이다. */
	static constexpr double SavedDisplaySeconds = 2.0;

	/** 완료 이벤트 안에서는 Busy가 남을 수 있어 화면이 매번 다시 조회한다. */
	EPDSaveStatus GetStatus() const;
	/** 지금 나가면 최신 데이터가 저장되지 않을 수 있다(저장 대기·저장 중·재시도 대기·실패). */
	bool IsSaveAtRisk() const;
	/** 자동 재시도가 모두 실패해 수동 재저장을 제공한다. */
	bool CanRetrySave() const { return GetStatus() == EPDSaveStatus::Failed; }
	bool RequestRetrySave();

	static EPDSaveStatus ComputeStatus(bool bHasProfile, bool bRetryPending, bool bSaving, bool bLastSaveFailed,
		bool bDirty, double SecondsSinceSaved);
	/** 개인 저장 상태에 가장 최근 NPC 거래의 파일 저장 상태를 합친다. 다시 저장 중 > 실패 > 저장 중 > 저장 대기 > 저장됨 순으로 보인다. */
	static EPDSaveStatus MergeServiceSave(EPDSaveStatus ProfileStatus, bool bHasServiceSave, EPDServiceFileSaveState ServiceState,
		double SecondsSinceServiceChange);

protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;

private:
	UFUNCTION()
	void HandleSaveComplete(const FPDProfileSaveResult& Result);

	UPROPERTY(Transient)
	TObjectPtr<UPDProfileSubsystem> Profile;

	bool bLastSaveFailed = false;
	double LastSavedAt = -1.0;
};
