// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"

class UButton;
class UTextBlock;
class UObject;
class UUserWidget;
class UWidget;
class UPDItemDefinition;
class UPDItemMagazineTrait;
class UPDUITheme;
struct FPDItemInstance;

/** 인벤토리 화면 위젯들이 같이 쓰는 표시 규칙이다. 클라이언트에서만 쓴다. */
namespace PDInventoryUI
{
	/** 인벤토리 문구 String Table(ST_Inventory)의 경로다. */
	extern const TCHAR* const TextTableId;

	/** ST_Inventory의 문구다. 원문은 Scripts/Localization/ST_Inventory.csv에서 고친다. */
	FText GetText(const TCHAR* Key);

	/** 위젯이 따르는 UI 테마다. 항상 유효하다. */
	const UPDUITheme& GetTheme(const UWidget* Widget);

	/** 칸·타일·이름표 안의 작은 글자 크기다. 본문 크기에서 줄여 쓴다. */
	int32 GetSmallFontSize(const UPDUITheme& Theme);

	/** 패널 제목·메뉴 버튼 글자 크기다. */
	int32 GetLabelFontSize(const UPDUITheme& Theme);

	/** 패널 제목 줄·이름표 배경색이다. */
	FLinearColor GetHeaderColor(const UPDUITheme& Theme);

	/** 패널 본문·장착칸 배경색이다. */
	FLinearColor GetBodyColor(const UPDUITheme& Theme);

	/** 빈 칸 배경색이다. */
	FLinearColor GetCellColor(const UPDUITheme& Theme);

	/** 끄는 아이템을 놓을 수 있는지 알리는 색이다. 미리보기처럼 비쳐 보여야 하면 bTranslucent를 켠다. */
	FLinearColor GetDropColor(const UPDUITheme& Theme, bool bValid, bool bTranslucent = false);

	/**
	 * 인벤토리 부품의 고정 색·글꼴을 테마로 칠한다. 위젯 이름으로 역할을 정한다.
	 *   Border_ScreenDim: 화면 어둡게 / Border_Header·Border_Label: 제목 줄 / Border_Body·Border_SlotBody·Panel_Content·Panel_Sections: 본문
	 *   Border_Cell: 빈 칸 / Panel_Menu·Border_Tooltip: 메뉴·툴팁 상자 / Button: 올림·누름 강조색
	 *   Text_PanelTitle: 제목 / Text_SectionName·Text_SlotName·Text_Desc·Text_Stats: 작은 보조 글자 / Text_Status: 강조 글자
	 * 실행 중 바뀌는 색(타일 배경, 선택·손에 듦, 툴팁 아이템 이름)은 칠하지 않고 글꼴만 맞춘다.
	 */
	void ApplyTheme(UUserWidget& Widget);

	/** 이 위젯이 속한 게임 인스턴스의 카탈로그에서 정의를 찾는다. 없으면 null이다. */
	const UPDItemDefinition* FindDefinition(const UObject* WorldContext, const FPDItemInstance& Item);

	/** 표시 이름이다. 정의나 이름이 없으면 ItemId를 그대로 보여 준다. */
	FText GetDisplayName(const UPDItemDefinition* Definition, const FPDItemInstance& Item);

	/** 탄 종류의 표시 이름이다. 정의가 없으면 태그 이름이다. */
	FText GetAmmoDisplayName(const UObject* WorldContext, const FGameplayTag& AmmoItemId);

	/** 타일 배경색이다. 무기·탄약·그 밖의 아이템으로 나눈다. */
	FLinearColor GetItemColor(const UPDItemDefinition* Definition);

	/** 탄창이 있는 무기면 그 설정이다. */
	const UPDItemMagazineTrait* FindMagazine(const UPDItemDefinition* Definition);

	/** 타일 오른쪽 아래 숫자다. 쌓인 수량(2 이상) 또는 무기 장전 탄(장전/용량)이다. 없으면 빈 문구다. */
	FText GetCornerText(const UPDItemDefinition* Definition, const FPDItemInstance& Item);

	/** 요청 결과를 사용자에게 보여 줄 문구다. 반영됐으면 빈 문구다. */
	FText DescribeResult(const FPDInventoryCommandResult& Result);

	/** 버튼 안 첫 글자 위젯의 문구를 바꾼다. WBP마다 글자 위젯 이름이 달라 내용을 훑어 찾는다. */
	void SetButtonLabel(UButton* Button, const FText& Label);

	/** 버튼 안 첫 글자 위젯이다. 없으면 null이다. */
	UTextBlock* FindButtonLabel(UButton* Button);

	/** 퀵슬롯 번호(0~3)에 지금 매핑된 키다. Context의 플레이어 매핑을 못 읽으면 기본 키(3~6)다. */
	FKey GetQuickslotKey(int32 Quickslot, const UUserWidget* Context);

	/** 퀵슬롯 번호(0~3)가 쓰는 키 이름이다. Context가 없으면 기본 키 숫자(3~6)다. */
	FText GetQuickslotKeyText(int32 Quickslot, const UUserWidget* Context = nullptr);

	/** 이 키가 가리키는 퀵슬롯 번호(0~3)다. 아니면 INDEX_NONE이다. */
	int32 FindQuickslotForKey(const FKey& Key, const UUserWidget* Context);
}
