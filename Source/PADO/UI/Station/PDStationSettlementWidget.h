// Copyright PADO. All Rights Reserved.
#pragma once

#include "UI/Station/PDStationPrepWidget.h"
#include "PDStationSettlementWidget.generated.h"

/** S20: 귀환 후 교환 완료와 방장의 정상 세션 종료를 안내하는 전용 화면. */
UCLASS()
class PADO_API UPDStationSettlementWidget : public UPDStationPrepWidget
{
	GENERATED_BODY()
protected:
	virtual bool IsSettlementView() const override { return true; }
};
