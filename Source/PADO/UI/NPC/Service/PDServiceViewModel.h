// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "NPC/Service/Struct/PDServiceRequest.h"
#include "NPC/Service/Struct/PDServiceResult.h"
#include "NPC/Service/Enum/PDServiceFileSaveState.h"
#include "PDServiceViewModel.generated.h"

class UPDServiceRequestSubsystem;

/**
 * NPC 서비스 요청의 화면 상태다. 요청은 `UPDServiceRequestSubsystem`으로 보내고, 결과를 문구(`ST_Service`)로 바꾼다.
 * 재화·물품·해금은 계산하지 않는다. 처리 중에는 bBusy, 시간이 지나 다시 보낼 수 있으면 bCanRetry다.
 * 다시 보낸 요청의 중복 결과(Duplicate)는 처리 완료로 보이고, 기다리는 요청이 있을 때의 Busy는 그 요청의 표시를 그대로 둔다.
 */
UCLASS(Blueprintable)
class PADO_API UPDServiceViewModel : public UPDViewModelBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, FieldNotify) FText StatusText;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bBusy = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bCanRetry = false;
	/** 표시가 바뀔 때마다 늘어난다. 화면은 이 값 하나만 지켜보면 된다. */
	UPROPERTY(BlueprintReadOnly, FieldNotify) int32 PresentationRevision = 0;
	UPROPERTY(BlueprintReadOnly) FPDServiceResult LastResult;
	/** 가장 최근 거래의 파일 저장 상태 문구다. 코어가 저장을 연결하기 전에는 비어 있다. 결과 문구(StatusText)와 따로 보인다. */
	UPROPERTY(BlueprintReadOnly, FieldNotify) FText SaveText;
	/** 파일 저장에 실패해 저장 다시 시도를 제공한다. 거래를 다시 보내는 bCanRetry와 별개다. */
	UPROPERTY(BlueprintReadOnly, FieldNotify) bool bCanRetrySave = false;

	/** 요청을 보낸다. 반환값은 Pending 또는 접수 전 거절(바로 문구가 바뀐다)이다. */
	UFUNCTION(BlueprintCallable) FPDServiceResult Request(const FPDServiceRequest& InRequest);
	/** 시간이 지나 끝난 요청을 같은 요청 번호로 다시 보낸다. */
	UFUNCTION(BlueprintCallable) FPDServiceResult Retry();
	/** 결과 문구를 지운다(창을 닫을 때 등). 처리 중이면 지우지 않는다. 저장 상태는 남는다. */
	UFUNCTION(BlueprintCallable) void ClearStatus();
	/** 코어의 기존 저장 재시도를 부른다(Esc 메뉴의 다시 저장과 같다). 거래는 다시 보내지 않는다. */
	UFUNCTION(BlueprintCallable) bool RetrySave();

	/** 결과를 화면 문구로 바꾼다. 부족분은 아이템 이름으로 보인다. 중복 결과는 빈 문구다. */
	static FText DescribeResult(const FPDServiceResult& Result, const UObject* WorldContext);
	/** 파일 저장 상태 문구(저장 대기·저장 중·저장 완료·저장 실패)다. */
	static FText DescribeSave(EPDServiceFileSaveState State);
	static FText Text(const TCHAR* Key);

protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;

private:
	UFUNCTION()
	void HandleRequestComplete(const FPDServiceResult& Result);
	void HandleSaveStateChanged();
	void Apply(const FPDServiceResult& Result);
	void ApplySave();
	void Notify();
	UPDServiceRequestSubsystem* GetRequests() const;

	/** 저장 다시 시도를 보낸 뒤 새 저장 상태가 오기 전까지 "다시 저장하는 중"으로 보인다. */
	bool bSaveRetryRequested = false;
	FDelegateHandle SaveStateHandle;
};
