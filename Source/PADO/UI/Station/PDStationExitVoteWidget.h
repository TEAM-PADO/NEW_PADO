// Copyright PADO. All Rights Reserved.
#pragma once

#include "UI/Station/PDStationPrepWidget.h"
#include "PDStationExitVoteWidget.generated.h"

/**
 * S20: 정거장 세션 종료 동의 투표 창이다. 방장은 투표를 시작·취소하고, 참가자는 동의·반대한다.
 * 참가자별 응답과 남은 시간, 마지막 결과를 보여 준다. 투표가 시작되면 정거장 HUD가 자동으로 연다.
 */
UCLASS()
class PADO_API UPDStationExitVoteWidget : public UPDStationPrepWidget
{
	GENERATED_BODY()
protected:
	virtual bool IsExitVoteView() const override { return true; }
};
