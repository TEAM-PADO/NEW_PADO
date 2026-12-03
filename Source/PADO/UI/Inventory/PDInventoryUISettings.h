#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "PDInventoryUISettings.generated.h"

class UTexture2D;
class UPDInventoryCellWidget;
class UPDInventoryItemWidget;
class UPDInventoryScreenWidget;
class UPDInventorySectionWidget;
class UPDInventorySlotGridWidget;
class UPDItemActionMenuWidget;
class UPDItemTooltipWidget;
class UPDQuantityDialogWidget;
class UPDStashPageTabsWidget;
class UPDUITheme;
class UPDInventoryPresentation;

/**
 * 상세 패널·툴팁의 능력치 막대가 가득 차는 기준값이다. 모든 화면이 같은 기준을 써야 비교가 된다.
 * "최악~최고" 쌍은 낮을수록 좋은 값(장전·사용 시간, 반동)을 뒤집어 막대가 길수록 좋게 읽히게 한다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDItemStatScales
{
	GENERATED_BODY()
	/** 한 발 피해(산탄은 산탄 수를 곱한 합)가 이 값이면 막대가 가득 찬다. */
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1")) float MaxDamage = 100.f;
	/** 분당 발사 수. */
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1")) float MaxFireRate = 600.f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1")) int32 MaxMagazine = 30;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "0", Units = "s")) float ReloadBest = 1.5f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "0", Units = "s")) float ReloadWorst = 4.5f;
	/** 한 발당 위 반동(도). 안정성 막대로 뒤집어 보인다. */
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "0")) float RecoilBest = 0.3f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "0")) float RecoilWorst = 3.f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1")) float MaxHeadshotMultiplier = 3.f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1")) int32 MaxArmorGrade = 3;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1")) int32 MaxPenetration = 3;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "0.1")) float MaxAmmoDamageMultiplier = 2.f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1")) float MaxHeal = 100.f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "0", Units = "s")) float UseTimeBest = 1.f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "0", Units = "s")) float UseTimeWorst = 6.f;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1")) int32 MaxContainerSlots = 20;
	/** 칸 수가 이 값 이하면 수납 칸을 한 칸씩 끊어 보인다. 넘으면 연속 막대다. */
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "0")) int32 MaxSteppedContainerSlots = 8;
	UPROPERTY(Config, EditAnywhere, meta = (ClampMin = "1", Units = "kg")) float MaxCarryWeightBonus = 40.f;
};

/** 아이콘 텍스처에서 투명 여백을 뺀 그림 영역(0~1 UV)이다. 패키지 빌드는 원본 픽셀이 없어 이 값을 쓴다. */
USTRUCT(BlueprintType)
struct PADO_API FPDIconContentBounds
{
	GENERATED_BODY()
	UPROPERTY(Config, EditAnywhere) FVector2D Min = FVector2D::ZeroVector;
	UPROPERTY(Config, EditAnywhere) FVector2D Max = FVector2D::UnitVector;
};

/**
 * 화면별 표시 설정과 공통 입력·아이템 종류 색이다.
 * WBP 참조·크기·화면별 디자인 차이는 MainPresentation / TradePresentation 에셋에서 정한다.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "PADO Inventory UI"))
class PADO_API UPDInventoryUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> MainPresentation;
	UPROPERTY(Config, EditAnywhere, Category = "Presentation")
	TSoftObjectPtr<UPDInventoryPresentation> TradePresentation;
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** 상세 패널·툴팁 능력치 막대의 가득 참 기준이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Stat Bars")
	FPDItemStatScales StatScales;

	/**
	 * 상세 패널의 큰 아이콘이 여백 없이 그림만 채우도록 쓰는 영역이다. 에디터는 원본 픽셀에서 바로 계산하고,
	 * 패키지 빌드를 위해 RefreshIconContentBounds로 저장해 둔다.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Item Icons")
	TMap<TSoftObjectPtr<UTexture2D>, FPDIconContentBounds> IconContentBounds;

	/** /Game/PADO 아래 아이템 아이콘(T_Icon*, *_Icon)의 그림 영역을 다시 계산해 기본 설정에 저장한다. */
	UFUNCTION(CallInEditor, Category = "Item Icons")
	void RefreshIconContentBounds();

	/** Tab·I로 여는 인벤토리 화면이다. GameMenu 레이어에 올린다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDInventoryScreenWidget> InventoryScreenClass;

	/** 나누기·버리기 수량 입력창이다. Modal 레이어에 올린다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDQuantityDialogWidget> QuantityDialogClass;

	/** 개인 창고의 검색·정렬·빠른 보관 위젯이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Widgets")
	TSoftClassPtr<UPDStashPageTabsWidget> StashControlsClass;

	/** 이전 표시 설정의 호환 색이다. 현재 메인/NPC 색은 Presentation의 ItemPalette에서 편집한다. */
	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor WeaponColor = FLinearColor(0.32f, 0.22f, 0.12f, 1.0f);

	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor AmmoColor = FLinearColor(0.14f, 0.24f, 0.18f, 1.0f);

	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor DefaultItemColor = FLinearColor(0.16f, 0.18f, 0.22f, 1.0f);

	/** 상자·시체에서 아직 정체를 확인하지 않은 아이템 타일 색이다. */
	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor UnrevealedItemColor = FLinearColor(0.08f, 0.08f, 0.09f, 1.0f);

	/** 정체가 드러난 좋은 아이템(Reveal Highlight)을 강조하는 색이다. */
	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "Legacy Colors")
	FLinearColor HighlightItemColor = FLinearColor(0.75f, 0.55f, 0.1f, 1.0f);
};
