// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UCommonTextBlock;
class UPanelWidget;
class UPDUITheme;
class UVerticalBox;
class UWidgetTree;
struct FPDStationMemberView;
struct FPDStationRegionOption;
struct FSlateBrush;

/** 정거장·레이드 진행 화면이 함께 쓰는 위젯 생성 도우미다. 테마 값을 직접 읽어 글자색·크기를 정한다. */
namespace PDStationUI
{
	/** 문 화면과 HUD가 같은 지역 이미지를 사용한다. 시청 기본 그림은 실제 CityHall에만 적용한다. */
	FSlateBrush RegionThumbnail(const FPDStationRegionOption& Region);
	/** 테마의 본문(또는 제목) 글꼴·크기·색으로 글자 블록을 만들어 Parent에 붙인다. */
	UCommonTextBlock* AddText(UWidgetTree& Tree, UPanelWidget& Parent, const UPDUITheme& Theme, const FText& Label,
		FName Name = NAME_None, bool bTitle = false, bool bMuted = false);

	/**
	 * 참가자 목록을 다시 채운다. 준비한 참가자는 기본 글자색, 준비 전은 보조색으로 표시한다.
	 * bExitVote면 준비 대신 종료 투표 응답(동의·반대·응답 대기)을 보인다. 반대는 경고색이다.
	 */
	void FillMembers(UWidgetTree& Tree, UVerticalBox& List, const UPDUITheme& Theme, const TArray<FPDStationMemberView>& Members, bool bExitVote = false);
}
