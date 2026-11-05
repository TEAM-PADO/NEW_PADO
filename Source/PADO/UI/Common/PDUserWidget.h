// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "PDUserWidget.generated.h"

class UPDUITheme;

/**
 * 화면 안에 넣는 PADO 부품 위젯의 기반 클래스다. 기본 디자인은 WBP에서 정하고 공통 테마는 선택해서 쓴다.
 * 레이어에 올리는 화면은 UPDActivatableWidget을 쓴다.
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDUserWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	const TSoftObjectPtr<UPDUITheme>& GetThemeOverride() const { return ThemeOverride; }
	bool ShouldApplyUITheme() const { return bApplyUITheme; }

protected:
	virtual void NativePreConstruct() override;

	/** 켠 부품만 공통 테마의 글자·색·배경을 사용한다. 크기·여백은 WBP에서 정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bApplyUITheme = false;

	/** 지정하면 이 부품과 안의 위젯은 바깥 화면의 테마 대신 이 테마를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	TSoftObjectPtr<UPDUITheme> ThemeOverride;
};
