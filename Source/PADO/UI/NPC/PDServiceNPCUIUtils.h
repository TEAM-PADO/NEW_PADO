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
struct FPDQuestDefinition;
struct FPDQuestSnapshot;

/** 캠프 서비스 NPC를 NPC 창(WBP_NPCTrade)에 보여 주는 규칙이다. 실제 거래·제작·의뢰·연구는 아직 연결 전이다. */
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

	/** NPC 데이터의 의뢰 중 의뢰 표(`UPDUISettings::NPCQuestTable`)에 있는 첫 의뢰다. 없으면 null이다. 여러 의뢰 목록은 의뢰 화면 작업에서 붙인다. */
	const FPDQuestDefinition* FindFirstQuest(const APDServiceNPC& NPC);

	/** NPC의 첫 의뢰를 의뢰 화면 상태로 만든다. 진행 저장 전이라 항상 수락 전이다. 의뢰가 없으면 거짓이다. */
	bool MakeQuestSnapshot(const APDServiceNPC& NPC, FPDQuestSnapshot& OutSnapshot);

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

	/**
	 * 의뢰를 지금 제출할 수 있는지다. 재료가 인벤토리+창고에 충분하고 재료·보상·해금 아이템 정의가 모두 있어야 한다
	 * (정의가 없으면 서버가 제출을 거절하므로 화면도 제출 가능으로 보이지 않는다).
	 */
	bool CanSubmitQuest(const FPDServiceQuestData& Quest, const UPDInventoryComponent* Inventory,
		const UPDServiceComponent* Service=nullptr,FName QuestId=NAME_None);
	/** 이 NPC 이름표의 의뢰 표시다. 제출 가능한 수락 의뢰가 있으면 "?", 아니면 수락할 수 있는 의뢰가 있으면 "!"다. 보스(자동) 의뢰는 제외한다. */
	EPDQuestMarker GetQuestMarker(const APDServiceNPC& NPC, const UPDServiceComponent& Service, const UPDInventoryComponent* Inventory);
}
