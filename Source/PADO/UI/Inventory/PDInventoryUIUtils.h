// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PADO/Inventory/Struct/PDInventoryCommandStruct.h"

class UButton;
class UTextBlock;
class UObject;
class UPDItemDefinition;
class UPDItemMagazineTrait;
struct FPDItemInstance;

/** 인벤토리 화면 위젯들이 같이 쓰는 표시 규칙이다. 클라이언트에서만 쓴다. */
namespace PDInventoryUI
{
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

	/** 퀵슬롯 번호(0~3)가 쓰는 키 숫자(3~6)다. */
	FText GetQuickslotKeyText(int32 Quickslot);
}
