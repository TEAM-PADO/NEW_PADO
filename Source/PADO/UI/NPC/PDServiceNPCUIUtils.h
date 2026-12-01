// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/Enum/PDServiceNPCRole.h"
#include "UI/NPC/Enum/PDQuestMarker.h"
#include "UI/NPC/Enum/PDServiceTab.h"

class APDServiceNPC;
class UDataTable;
class UPDServiceComponent;
struct FPDServiceQuestData;
class UPDNPCTradeWidget;
struct FPDNPCData;

/** 캠프 서비스 NPC의 탭과 표시 데이터를 구성한다. */
namespace PDServiceNPCUI
{
	/**
	 * NPC 데이터의 서비스를 순서대로 탭으로 바꾼다. Buy·Sell → 거래(하나), Craft → 제작, CoreCraft → 코어 제작,
	 * Research → 연구. 맡은 의뢰가 있으면 끝에 의뢰 탭을 붙인다.
	 */
	TArray<EPDServiceTab> GetTabs(const FPDNPCData& Data);

	/** 이 NPC의 탭이다. 데이터 행이 없으면 거래 탭 하나다(설정 오류, 경고를 남긴다). */
	TArray<EPDServiceTab> GetTabs(const APDServiceNPC& NPC);

	/** 탭 설명 문구 키다(ST_NPC). 의뢰 탭은 의뢰 화면이 그리므로 없다. */
	TArray<const TCHAR*> GetTabLineKeys(EPDServiceNPCRole Role, EPDServiceTab Tab);

	/** 창의 제목(이름표 문구)·탭·설명·인사를 NPC 데이터에 맞추고 대화 화면을 연다. */
	void ConfigureScreen(UPDNPCTradeWidget& Screen, const APDServiceNPC& NPC);

	/** NPC의 인사 대사다(ST_NPC Greeting.<NPC 행>, 없으면 Greeting.Default). */
	FText GetGreeting(const APDServiceNPC& NPC);

	/** 제출 가능한 의뢰를 우선하고, 다음으로 수락할 수 있는 의뢰를 표시한다. */
	EPDQuestMarker GetQuestMarker(const FPDNPCData* Data, const UPDServiceComponent& Service);
}
