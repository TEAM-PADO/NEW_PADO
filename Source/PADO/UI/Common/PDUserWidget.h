// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "PDUserWidget.generated.h"

class UPDUITheme;

/**
 * 화면 안에 넣는 PADO 부품 위젯의 기반 클래스다. 만들어질 때 UI 테마를 자동으로 적용한다.
 * 레이어에 올리는 화면은 UPDActivatableWidget을 쓴다.
 */
UCLASS(Abstract, Blueprintable)
class PADO_API UPDUserWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	const TSoftObjectPtr<UPDUITheme>& GetThemeOverride() const { return ThemeOverride; }

protected:
	virtual void NativePreConstruct() override;

	/** 끄면 이 부품의 글자·배경에 UI 테마를 적용하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	bool bApplyUITheme = true;

	/** 지정하면 이 부품과 안의 위젯은 바깥 화면의 테마 대신 이 테마를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|UI|Theme")
	TSoftObjectPtr<UPDUITheme> ThemeOverride;
};
