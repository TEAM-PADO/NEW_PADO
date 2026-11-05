// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class APlayerState;
class UWorld;

/** 지도 화면과 방위 표시줄이 같이 쓰는 핑 표시 규칙입니다. */
namespace PDMapUI
{
	/** 정거장·레이드의 복제된 참가자 순서로 정한 식별 색입니다(`UPDUISettings::MapPingColors`). */
	PADO_API FLinearColor PingColor(const UWorld* World, const APlayerState* Owner);
	/** 이름 첫 글자입니다. 이름이 없으면 "?"입니다. */
	PADO_API FText Initial(const APlayerState* Owner);
	/**
	 * From에서 Yaw(도)를 보고 있을 때 To가 있는 방향입니다. OutOffset은 -180~180(오른쪽이 +), OutMeters는 수평 거리(m)입니다.
	 * 방위 표시줄은 월드 +X를 북쪽(0도)으로 씁니다.
	 */
	PADO_API void BearingTo(const FVector& From, float Yaw, const FVector& To, float& OutOffset, float& OutMeters);
	/** 화면에 보일 대략 거리 문구입니다(10m 단위, 10m 안은 1m 단위). */
	PADO_API FText DistanceText(float Meters);
	/** 지도 문구(`ST_RaidHUD`의 `Map.*`)입니다. */
	PADO_API FText Text(const TCHAR* Key);
}
