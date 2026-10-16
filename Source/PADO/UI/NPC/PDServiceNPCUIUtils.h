// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/Enum/PDServiceNPCRole.h"
#include "UI/NPC/Enum/PDServiceTab.h"
#include "UI/NPC/Struct/PDTradeSnapshot.h"

class APDServiceNPC;
class UPDInventoryComponent;
class UPDNPCTradeWidget;
class UPDTradeInventoryPanel;
struct FPDQuestSnapshot;

/** 정거장 서비스 NPC를 NPC 창(WBP_NPCTrade)에 보여 주는 규칙이다. 실제 거래·제작·의뢰·강화는 아직 연결 전이다. */
namespace PDServiceNPCUI
{
	/** 기획(다음 개발 범위)의 네 NPC 기능이다. 보급상인·가구 상인은 거래만 한다. */
	TArray<EPDServiceTab> GetTabs(EPDServiceNPCRole Role);

	/** 탭 설명 문구 키다(ST_NPC). 의뢰 탭은 의뢰 화면이 그리므로 없다. */
	TArray<const TCHAR*> GetTabLineKeys(EPDServiceNPCRole Role, EPDServiceTab Tab);

	/** 창의 제목·탭·설명을 NPC 역할에 맞춘다. 첫 탭을 연다. */
	void ConfigureScreen(UPDNPCTradeWidget& Screen, const APDServiceNPC& NPC);

	/** NPC 의뢰 표의 행을 의뢰 화면 상태로 만든다. 진행 저장 전이라 항상 수락 전이다. 의뢰가 없으면 거짓이다. */
	bool MakeQuestSnapshot(const APDServiceNPC& NPC, FPDQuestSnapshot& OutSnapshot);

	/** 이 NPC 상점의 ID다(역할마다 하나). */
	FName GetShopId(const APDServiceNPC& NPC);

	/**
	 * 내 인벤토리로 만든 판매 미리보기다. 가방·배낭의 묶음마다 판매 칸에 올릴 수 있는 항목이 하나씩 있다.
	 * 가격·크레딧은 거래 연결 전이라 정하지 않는다(bPreviewOnly). 서버 거래가 붙으면 서버가 보낸 상태로 바뀐다.
	 */
	FPDTradeSnapshot MakeSellPreview(const UPDInventoryComponent& Inventory, const APDServiceNPC& NPC, int64 Revision, const UObject* WorldContext);

	/** NPC 창 왼쪽 칸에 인벤토리를 붙이고, 끌어 놓기·더블클릭을 판매 칸 등록에, 인벤토리 변화를 판매 목록에 잇는다. */
	void ConnectInventory(UPDNPCTradeWidget& Screen, UPDTradeInventoryPanel& Panel, const APDServiceNPC& NPC);
}
