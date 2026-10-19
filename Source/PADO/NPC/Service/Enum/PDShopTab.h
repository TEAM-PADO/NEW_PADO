// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PDShopTab.generated.h"

/** 보급상인 구매 목록의 탭입니다. PM `Items.csv`의 `Category`에서 정합니다(UI 문서 §5). */
UENUM(BlueprintType)
enum class EPDShopTab : uint8
{
	/** Weapon */
	Weapon,
	/** Ammo */
	Ammo,
	/** Armor · Helmet · Backpack */
	Gear,
	/** Consumable(회복품·수류탄) */
	Consumable,
	/** 상점에서 팔지 않는 분류(재료·코어·전시품 등). 탭 없는 목록은 모두 보입니다. */
	Other
};
