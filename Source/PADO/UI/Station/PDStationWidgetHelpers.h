// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UCommonTextBlock;
class UPanelWidget;
class UPDUITheme;
class UVerticalBox;
class UWidgetTree;
class UUserWidget;
class UPDStationMemberWidget;
struct FPDStationMemberView;
struct FPDStationRegionOption;
struct FSlateBrush;

/** 정거장 이미지와 참가자 표시 데이터 도우미다. 고정 레이아웃은 WBP가 소유한다. */
namespace PDStationUI
{
	/** 문 화면과 HUD가 같은 지역 이미지를 사용한다. 시청 기본 그림은 실제 CityHall에만 적용한다. */
	FSlateBrush RegionThumbnail(const FPDStationRegionOption& Region);
	/**
	 * 참가자 목록을 다시 채운다. 준비한 참가자는 기본 글자색, 준비 전은 보조색으로 표시한다.
	 * bExitVote면 준비 대신 종료 투표 응답(동의·반대·응답 대기)을 보인다. 반대는 경고색이다.
	 */
	void FillMembers(UUserWidget& Owner,UVerticalBox& List,const UPDUITheme& Theme,const TArray<FPDStationMemberView>& Members,UCommonTextBlock* Prototype,bool bExitVote = false,TSubclassOf<UPDStationMemberWidget> MemberClass=nullptr);
}
