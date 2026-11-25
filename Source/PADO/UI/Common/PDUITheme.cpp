#include "UI/Common/PDUITheme.h"
#include "UI/PDUISettings.h"
#include "UI/PDActivatableWidget.h"
#include "UI/Common/PDUserWidget.h"
#include "Components/Widget.h"

const UPDUITheme* UPDUITheme::Get()
{
	const auto Theme = GetDefault<UPDUISettings>()->Theme.LoadSynchronous();
	return Theme ? Theme : GetDefault<UPDUITheme>();
}

const UPDUITheme* UPDUITheme::Resolve(const UWidget* Widget)
{
	// 디자이너에서 만든 위젯의 Outer는 WidgetTree → 그 트리를 가진 위젯 순서라 바깥 화면까지 따라 올라갈 수 있다.
	for (const UObject* Object = Widget; Object; Object = Object->GetOuter())
	{
		TSoftObjectPtr<UPDUITheme> Override;
		if (const auto* Screen = Cast<UPDActivatableWidget>(Object))
		{
			Override = Screen->GetThemeOverride();
		}
		else if (const auto* Part = Cast<UPDUserWidget>(Object))
		{
			Override = Part->GetThemeOverride();
		}
		if (!Override.IsNull())
		{
			if (const UPDUITheme* Theme = Override.LoadSynchronous())
			{
				return Theme;
			}
		}
	}
	return Get();
}
