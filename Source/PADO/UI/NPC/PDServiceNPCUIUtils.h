// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/Enum/PDServiceNPCRole.h"
#include "UI/NPC/Enum/PDQuestMarker.h"
#include "UI/NPC/Enum/PDServiceTab.h"
#include "UI/NPC/Struct/PDTradeSnapshot.h"

class APDServiceNPC;
class UDataTable;
class UPDInventoryComponent;
class UPDServiceComponent;
struct FPDServiceQuestData;
struct FPDServiceItemData;
class UPDNPCTradeWidget;
class UPDTradeInventoryPanel;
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

	/** 이 NPC 상점의 ID다(역할마다 하나). */
	FName GetShopId(const APDServiceNPC& NPC);
	/** Display the real prerequisite quests for a locked catalog item or recipe. */
	FText GetItemUnlockText(const FPDServiceItemData& Item, const UDataTable* Quests);

	/**
	 * 내 인벤토리로 만든 판매 미리보기다. 가방·배낭의 묶음마다 판매 칸에 올릴 수 있는 항목이 하나씩 있다.
	 * 가격·크레딧은 거래 연결 전이라 정하지 않는다(bPreviewOnly). 서버 거래가 붙으면 서버가 보낸 상태로 바뀐다.
	 */
	FPDTradeSnapshot MakeSellPreview(const UPDInventoryComponent& Inventory, const APDServiceNPC& NPC, int64 Revision, const UObject* WorldContext);

	/** NPC 창 왼쪽 칸에 인벤토리를 붙이고, 끌어 놓기·더블클릭을 판매 칸 등록에, 인벤토리 변화를 판매 목록에 잇는다. */
	void ConnectInventory(UPDNPCTradeWidget& Screen, UPDTradeInventoryPanel& Panel, const APDServiceNPC& NPC);

	/** 이 NPC 이름표의 의뢰 표시다. 제출 가능한 수락 의뢰가 있으면 "?", 아니면 수락할 수 있는 의뢰가 있으면 "!"다. 보스(자동) 의뢰는 제외한다. */
	EPDQuestMarker GetQuestMarker(const APDServiceNPC& NPC, const UPDServiceComponent& Service, const UPDInventoryComponent* Inventory);
}
