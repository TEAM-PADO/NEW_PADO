#pragma once

#include "Blueprint/UserWidget.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "UI/Common/PDProgressBar.h"

/** 저장된 위젯을 찾아 값만 갱신한다. 위젯 생성·배치·글꼴 변경은 여기서 하지 않는다. */
namespace PDRaidHUDUMG
{
	template<typename T> T* Find(const UUserWidget* Scope, const TCHAR* Name)
	{
		return Scope ? Cast<T>(Scope->GetWidgetFromName(FName(Name))) : nullptr;
	}
	inline void Show(UWidget* Widget, bool bVisible)
	{
		if (Widget) Widget->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	/** 공용 바(UPDProgressBar)와 기본 ProgressBar 둘 다 받는다. WBP가 어느 쪽을 써도 같은 이름이면 된다. */
	inline void Percent(UWidget* Widget, float Value)
	{
		if (auto* Bar = Cast<UPDProgressBar>(Widget)) Bar->SetPercent(Value);
		else if (auto* Legacy = Cast<UProgressBar>(Widget)) Legacy->SetPercent(Value);
	}
	inline void Text(const UUserWidget* Scope, const TCHAR* Name, const FText& Value)
	{
		if (auto* Widget = Find<UTextBlock>(Scope, Name)) Widget->SetText(Value);
	}
	inline void Texture(const UUserWidget* Scope, const TCHAR* Name, UTexture2D* Value)
	{
		if (auto* Widget = Find<UImage>(Scope, Name))
		{
			if (Value) Widget->SetBrushFromTexture(Value, false);
			Show(Widget, Value != nullptr);
		}
	}
}
