// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "PDRaidLoadingWidget.generated.h"

class APDRaidGameState;

/**
 * 레이드 진입 로딩 표시(S04 레이드 쪽)다. 레이드 맵에 도착한 뒤 모든 참가자가 로딩을 마칠 때까지 보이고,
 * 네트워크 코어의 레이드 상태가 진행 중으로 바뀌면 스스로 닫힌다. 게임 입력은 막지 않는다.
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

private:
	void BindToRaidState();

	UFUNCTION()
	void HandleRaidStateChanged();

	TWeakObjectPtr<APDRaidGameState> RaidState;
	FTimerHandle RetryHandle;
	int32 RetryCount = 0;
};
