// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "PDRaidLoadingWidget.generated.h"

class APDPlayerController;
class APDRaidGameState;
class UCommonTextBlock;

/**
 * 레이드 진입 로딩 표시(S04 레이드 쪽)다. 레이드 맵에 도착한 뒤 모든 참가자가 로딩을 마칠 때까지 보이고,
 * 네트워크 코어의 레이드 상태가 진행 중으로 바뀌면 스스로 닫힌다. 게임 입력은 막지 않는다.
 * 전원 로딩 뒤 출격 기록을 저장하는 동안에는 저장 안내를 보이고, 본인 저장이 실패하면 재시도·나가기 확인창을 띄운다.
 */
UCLASS()
class PADO_API UPDRaidLoadingWidget : public UPDActivatableWidget
{
	GENERATED_BODY()

public:
	UPDRaidLoadingWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	friend class FPDRaidLoadingTest;
	friend class FPDDesignDViewsTest;
	void BindToRaidState();
	/** 출격 기록 저장 대기·실패에 맞춰 상태 문구를 고친다. */
	void RefreshStatus();
	void ShowSaveFailedDialog();

	UFUNCTION()
	void HandleRaidStateChanged();

	UFUNCTION()
	void HandleRequestResult(FName Request, bool bSuccess, const FString& Reason);

	UFUNCTION()
	void HandleGameExitFailed(const FString& Error);

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UCommonTextBlock> StatusText;

	TWeakObjectPtr<APDRaidGameState> RaidState;
	TWeakObjectPtr<APDPlayerController> BoundController;
	FTimerHandle RetryHandle;
	int32 RetryCount = 0;
	/** 본인 출격 기록 저장이 실패해 재시도나 나가기를 기다린다. */
	bool bStartSaveFailed = false;
	float StatusRefreshRemaining = 0.f;
};
