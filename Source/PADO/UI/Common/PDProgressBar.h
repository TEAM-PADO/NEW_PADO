// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "PDProgressBar.generated.h"

/** 공용 진행 바의 모양이다. 배치한 WBP 디테일에서 고치며, C++은 기본값만 준다. */
USTRUCT(BlueprintType)
struct PADO_API FPDProgressBarStyle
{
	GENERATED_BODY()

	/** 빈 칸(바탕) 색이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Color")
	FLinearColor TrackColor = FLinearColor(0.f, 0.f, 0.f, .45f);
	/** 바탕 테두리 색이다. 투명이면 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Color")
	FLinearColor OutlineColor = FLinearColor(1.f, 1.f, 1.f, .12f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Color", meta = (ClampMin = "0"))
	float OutlineWidth = 1.f;
	/** 채움 색이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Color")
	FLinearColor FillColor = FLinearColor(.86f, .93f, .93f, 1.f);
	/** 채움 위쪽에 얹는 밝은 띠의 세기다(0이면 없음). 바가 평평해 보이지 않게 한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Color", meta = (ClampMin = "0", ClampMax = "1"))
	float HighlightStrength = .22f;
	/** 채움 끝에 그리는 밝은 머리의 너비다(0이면 없음). 진행 중인 바에 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Color", meta = (ClampMin = "0"))
	float HeadWidth = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Color")
	FLinearColor HeadColor = FLinearColor::White;

	/** 값이 이 비율 이하이면 채움 색이 LowColor로 바뀐다. 0이면 쓰지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Low", meta = (ClampMin = "0", ClampMax = "1"))
	float LowThreshold = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Low")
	FLinearColor LowColor = FLinearColor(.86f, .26f, .18f, 1.f);

	/** 비교 값(Preview Percent)이 현재보다 클 때 늘어나는 부분의 색이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compare")
	FLinearColor IncreaseColor = FLinearColor(.25f, .78f, .45f, 1.f);
	/** 비교 값이 현재보다 작을 때 줄어드는 부분의 색이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Compare")
	FLinearColor DecreaseColor = FLinearColor(.86f, .3f, .22f, 1.f);

	/** 모서리 반경이다. 바 높이의 절반을 넘으면 알약 모양이 된다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0"))
	float CornerRadius = 2.f;
	/** 칸 수다. 2 이상이면 칸 사이를 Segment Gap만큼 끊어 능력치 눈금처럼 보인다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0", ClampMax = "40"))
	int32 Segments = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0"))
	float SegmentGap = 2.f;
	/** 아무 크기도 정하지 않은 자리에서의 크기다. 보통 놓인 칸 크기를 따른다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape")
	FVector2D DesiredSize = FVector2D(160.f, 6.f);

	/** 값이 바뀔 때 채움이 따라가는 속도(초당 비율)다. 0이면 즉시 바뀐다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion", meta = (ClampMin = "0"))
	float FillSpeed = 0.f;
};

/**
 * PADO 공용 진행 바다. 행동 게이지·탈출 게이지·숨 참기·능력치 바가 같이 쓴다.
 * 값은 Percent(0~1), 비교 값은 Preview Percent(음수면 없음)다. 모양은 Style을 배치한 WBP에서 정한다.
 */
UCLASS(meta = (DisplayName = "PD Progress Bar"))
class PADO_API UPDProgressBar : public UWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "PADO|Progress")
	void SetPercent(float InPercent);
	/** 비교 값이다. 음수면 비교를 끈다(상점에서 장착품과 비교할 때 쓴다). */
	UFUNCTION(BlueprintCallable, Category = "PADO|Progress")
	void SetPreviewPercent(float InPercent);
	UFUNCTION(BlueprintCallable, Category = "PADO|Progress")
	void SetFillColor(FLinearColor InColor);
	/** 따라가는 중인 채움을 목표 값으로 바로 맞춘다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Progress")
	void SnapToTarget();

	UFUNCTION(BlueprintPure, Category = "PADO|Progress")
	float GetPercent() const { return Percent; }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Progress", meta = (UIMin = "0", UIMax = "1"))
	float Percent = .6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Progress", meta = (UIMin = "-1", UIMax = "1"))
	float PreviewPercent = -1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance")
	FPDProgressBarStyle Style;

	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<class SPDProgressBar> Bar;
};
