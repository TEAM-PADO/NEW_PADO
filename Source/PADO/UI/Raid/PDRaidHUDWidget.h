#pragma once

#include "CoreMinimal.h"
#include "UI/PDActivatableWidget.h"
#include "PDRaidHUDWidget.generated.h"

class UPDRaidHUDViewModel;
class UStringTable;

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
	/** 소프트 경로만 쓰면 cook에서 빠질 수 있으므로 기본 클래스가 테이블을 참조한다. */
	UPROPERTY() TObjectPtr<UStringTable> TextTable;
	UPROPERTY(Transient) TObjectPtr<UPDRaidHUDViewModel> ViewModel;
private:
	float RefreshRemaining = 0.f;
	int32 DisplayedWeapon = 0;
	float WeaponBlend[2] = { 0.f, 0.f };
	friend class FPDRaidHUDRenderTest;
};
