// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/ViewModel/PDViewModelBase.h"
#include "NPC/Service/Struct/PDServiceRequest.h"
#include "NPC/Service/Struct/PDServiceResult.h"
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

	/** 요청을 보낸다. 반환값은 Pending 또는 접수 전 거절(바로 문구가 바뀐다)이다. */
	UFUNCTION(BlueprintCallable) FPDServiceResult Request(const FPDServiceRequest& InRequest);
	/** 시간이 지나 끝난 요청을 같은 요청 번호로 다시 보낸다. */
	UFUNCTION(BlueprintCallable) FPDServiceResult Retry();
	/** 결과 문구를 지운다(창을 닫을 때 등). 처리 중이면 지우지 않는다. */
	UFUNCTION(BlueprintCallable) void ClearStatus();

	/** 결과를 화면 문구로 바꾼다. 부족분은 아이템 이름으로 보인다. 중복 결과는 빈 문구다. */
	static FText DescribeResult(const FPDServiceResult& Result, const UObject* WorldContext);
	static FText Text(const TCHAR* Key);

protected:
	virtual void OnViewModelInitialized() override;
	virtual void OnViewModelDeinitialized() override;
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) override;

private:
	UFUNCTION()
	void HandleRequestComplete(const FPDServiceResult& Result);
	void Apply(const FPDServiceResult& Result);
	void Notify();
	UPDServiceRequestSubsystem* GetRequests() const;
};
