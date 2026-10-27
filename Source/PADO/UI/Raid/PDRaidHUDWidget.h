#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "PDRaidHUDWidget.generated.h"

class UFontFace;
class UPDRaidHUDViewModel;
class UPDUITheme;
class UStringTable;
struct FCompositeFont;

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
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;

	/** 전환 속도·등급 색상·이미지를 코드 수정 없이 바꿀 수 있다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid", meta = (ClampMin = "0.01"))
	float WeaponSwapSeconds = 0.38f;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	TArray<FLinearColor> AmmoGradeColors;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	FSlateBrush BulletIcon;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	FSlateBrush EmptyWeaponIcon;
	/** 키 안내에 글자 대신 그릴 아이콘이다(예: 좌클릭·우클릭). 지정하지 않은 키는 이름을 글자로 보인다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	TMap<FKey, FSlateBrush> KeyIcons;
	/** 비우면 테마 본문 글꼴, 또는 기본 고딕체와 엔진 한글 대체 글꼴을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	FSlateFontInfo HUDFont;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid|Text", meta = (ClampMin = "0", ClampMax = "4"))
	int32 TextOutlineSize = 0;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid|Text")
	FVector2D TextShadowOffset = FVector2D::ZeroVector;
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid|Text")
	FLinearColor TextShadowColor = FLinearColor(0.f, 0.f, 0.f, .25f);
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
	/** 밝은 배경에서도 읽히도록 글자와 가는 선 둘레에 두르는 색이다. */
	UPROPERTY(EditDefaultsOnly, Category = "PADO|UI|Raid")
	FLinearColor OutlineColor = FLinearColor(0.f, .003f, .004f, .85f);
	/** 소프트 경로만 쓰면 cook에서 빠질 수 있으므로 기본 클래스가 테이블을 참조한다. */
	UPROPERTY() TObjectPtr<UStringTable> TextTable;
	/** 기본 고딕체와 한글 대체 글꼴을 참조한다. */
	UPROPERTY() TObjectPtr<UFontFace> DefaultFontFace;
	UPROPERTY() TObjectPtr<UFontFace> FallbackFontFace;
	UPROPERTY(Transient) TObjectPtr<UPDRaidHUDViewModel> ViewModel;
private:
	/** 기존 E 대상 조회만 사용한다. 상호작용 요청이나 아이템 상태를 변경하지 않는다. */
	void RefreshLootPrompt(const FGeometry& Geometry);
	void HideLootPrompt();
	UPROPERTY(Transient) TObjectPtr<class UPDInteractionPromptWidget> LootPrompt;
	TWeakObjectPtr<AActor> LootPromptTarget;
	friend class FPDLootInteractionPromptTest;
	void HandleConfirmedHit();
	FDelegateHandle HitFeedbackHandle;
	FSlateFontInfo ResolveFont(const UPDUITheme& Theme) const;
	/** 설정의 HUD 배율과 사용자 UI 크기를 곱한 값이다. */
	static float GetHUDScale();
	TSharedPtr<const FCompositeFont> RuntimeFont;
	float RefreshRemaining = 0.f;
	int32 DisplayedWeapon = 0;
	float WeaponBlend[2] = { 0.f, 0.f };
	friend class FPDRaidHUDRenderTest;
};
