#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Raid/Struct/PDRaidHUDTypes.h"
#include "PDRaidHUDWidget.generated.h"

class UPDRaidHUDViewModel;
class UStringTable;

UENUM(BlueprintType)
enum class EPDRaidHUDPreview : uint8
{
	Empty, Equipped, Downed, Reviving, AmmoSelection, Extracting, Hit, Headshot, Blocked
};

/** 카메라 방위와 기존 복제 상태를 표시하는 비차단 HUD. 숫자 키 입력은 전투 코드가 처리한다. */
UCLASS(Blueprintable)
class PADO_API UPDRaidHUDWidget : public UPDActivatableWidget
{
	GENERATED_BODY()
public:
	UPDRaidHUDWidget(const FObjectInitializer& ObjectInitializer);
	UFUNCTION(BlueprintPure, Category = "PADO|UI|Raid")
	UPDRaidHUDViewModel* GetRaidViewModel() const { return ViewModel; }
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
	/** 디자이너에서만 쓰는 예시다. 게임의 체력·수량·상태를 변경하지 않는다. */
	UPROPERTY(EditAnywhere, Category = "PADO|HUD Designer|Preview")
	EPDRaidHUDPreview PreviewState = EPDRaidHUDPreview::Equipped;
	UPROPERTY(EditAnywhere, Category = "PADO|HUD Designer|Preview", meta = (ClampMin = "1", ClampMax = "4"))
	int32 PreviewPartySize = 3;
	UPROPERTY(EditAnywhere, Category = "PADO|HUD Designer|Preview")
	float PreviewYaw = 157.f;
	/** 무기 전환에 따른 크기만 변경한다. WBP의 위치·여백·글꼴은 덮어쓰지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Weapon", meta = (ClampMin = "1"))
	FVector2D ExpandedWeaponSize = FVector2D(176.f, 88.f);
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Weapon", meta = (ClampMin = "1"))
	FVector2D EmptyWeaponSize = FVector2D(120.f, 44.f);
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Weapon", meta = (ClampMin = "1"))
	float CompactWeaponHeight = 44.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Compass", meta = (ClampMin = "0.1"))
	float CompassUnitsPerDegree = 4.2f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Compass", meta = (ClampMin = "1"))
	float CompassPingReach = 250.f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|HUD Designer|Parts")
	TSubclassOf<UUserWidget> DamageNumberClass;

	/** 전환 속도·등급 색상·이미지를 코드 수정 없이 바꿀 수 있다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid|Presentation")
	FPDRaidHUDPresentation Presentation;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid", meta = (ClampMin = "0.01"))
	float WeaponSwapSeconds = 0.38f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	TArray<FLinearColor> AmmoGradeColors;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	FSlateBrush BulletIcon;
	/** 키 안내에 글자 대신 그릴 아이콘이다(예: 좌클릭·우클릭). 지정하지 않은 키는 이름을 글자로 보인다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	TMap<FKey, FSlateBrush> KeyIcons;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor HitMarkerColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor HeadshotMarkerColor = FLinearColor(1.f, .16f, .12f);
	/** 막힘(◇)은 회색이다. 관통 흰색, 머리 빨강(기획 15번 5-4). */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	FLinearColor BlockedMarkerColor = FLinearColor(.62f, .64f, .66f);
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat", meta = (ClampMin = "0", ClampMax = "1"))
	float HitSoundVolume = .5f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	TObjectPtr<class USoundBase> HitSound;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	TObjectPtr<class USoundBase> HeadshotSound;
	/** 막힘 확정 결과에 재생할 명중음이다. 비우면 일반 명중음을 사용한다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Combat")
	TObjectPtr<class USoundBase> BlockedSound;
	/** 소프트 경로만 쓰면 cook에서 빠질 수 있으므로 기본 클래스가 테이블을 참조한다. */
	UPROPERTY() TObjectPtr<UStringTable> TextTable;
	UPROPERTY(Transient) TObjectPtr<UPDRaidHUDViewModel> ViewModel;
private:
	void RefreshVisuals(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, bool bPreview = false);
	void RefreshDesignerPreview();
	void UpdateResponsiveScale(const FGeometry& Geometry, bool bPreview);
	void RefreshCombat(UPDRaidHUDViewModel& Data, const FGeometry& Geometry, float Scale, bool bPreview);
	UPROPERTY(Transient) TArray<TObjectPtr<UUserWidget>> DamageNumberWidgets;
	TMap<TWeakObjectPtr<UWidget>, FVector2D> AuthoredScales;
	TMap<TWeakObjectPtr<UWidget>, FVector2D> AuthoredTranslations;
	TMap<TWeakObjectPtr<class UProgressBar>, FLinearColor> AuthoredBarColors;
	/** 기존 E 대상 조회만 사용한다. 상호작용 요청이나 아이템 상태를 변경하지 않는다. */
	void RefreshLootPrompt(const FGeometry& Geometry);
	void HideLootPrompt();
	UPROPERTY(Transient) TObjectPtr<class UPDInteractionPromptWidget> LootPrompt;
	TWeakObjectPtr<AActor> LootPromptTarget;
	friend class FPDLootInteractionPromptTest;
	void HandleConfirmedHit();
	FDelegateHandle HitFeedbackHandle;
	/** 설정의 HUD 배율과 사용자 UI 크기를 곱한 값이다. */
	static float GetHUDScale();
	float RefreshRemaining = 0.f;
	int32 DisplayedWeapon = 0;
	float WeaponBlend[2] = { 0.f, 0.f };
	friend class FPDRaidHUDRenderTest;
};
