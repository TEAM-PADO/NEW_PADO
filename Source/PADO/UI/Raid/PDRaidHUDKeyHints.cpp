#include "UI/Raid/PDRaidHUDWidget.h"
#include "UI/Raid/PDRaidHUDUMG.h"

#include "Blueprint/WidgetTree.h"
#include "Components/PanelWidget.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Common/PDKeyHintWidget.h"
#include "UI/Common/PDProgressBar.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"

using PDRaidHUDUMG::Find;

// 키 안내와 숨 참기 게이지는 WBP_RaidHUD가 자리와 모양을 정한다. 여기서는 이름으로 찾아 값만 넣는다.
//  - "Key_Hints": 패널. 안내마다 KeyHintClass(WBP_RaidHUD_KeyHint) 한 칸을 만들어 넣는다.
//  - "Breath_Gauge": 숨 참기 묶음. 안의 "Hint_Breath"(키 안내)와 "Bar_Breath"(공용 바)를 갱신한다.

void UPDRaidHUDWidget::BindKeyHints()
{
	KeyHintList = Find<UPanelWidget>(this, TEXT("Key_Hints"));
	KeyHintEntries.Reset();
	if (UPanelWidget* List = KeyHintList.Get())
	{
		// 디자이너에 미리 놓은 칸이 있으면 그대로 재사용한다.
		for (UWidget* Child : List->GetAllChildren())
		{
			if (auto* Entry = Cast<UPDKeyHintWidget>(Child)) KeyHintEntries.Add(Entry);
		}
	}
	BreathGauge = GetWidgetFromName(TEXT("Breath_Gauge"));
	BreathBar = Find<UPDProgressBar>(this, TEXT("Bar_Breath"));
	BreathHint = Find<UPDKeyHintWidget>(this, TEXT("Hint_Breath"));
}

void UPDRaidHUDWidget::RefreshKeyHints(const UPDRaidHUDViewModel& Data)
{
	UPanelWidget* List = KeyHintList.Get();
	if (!List) return;
	while (KeyHintEntries.Num() < Data.KeyHints.Num())
	{
		UClass* EntryClass = KeyHintClass ? KeyHintClass.Get() : UPDKeyHintWidget::StaticClass();
		auto* Entry = WidgetTree ? WidgetTree->ConstructWidget<UPDKeyHintWidget>(EntryClass) : nullptr;
		if (!Entry) break;
		UPanelSlot* NewSlot = List->AddChild(Entry);
		// 새 칸은 디자이너에 놓인 첫 칸의 정렬·간격을 따른다.
		if (auto* Added = Cast<UVerticalBoxSlot>(NewSlot); Added && !KeyHintEntries.IsEmpty() && KeyHintEntries[0])
		{
			if (const auto* First = Cast<UVerticalBoxSlot>(KeyHintEntries[0]->Slot))
			{
				Added->SetHorizontalAlignment(First->GetHorizontalAlignment());
				Added->SetPadding(First->GetPadding());
			}
		}
		KeyHintEntries.Add(Entry);
	}
	for (int32 I = 0; I < KeyHintEntries.Num(); ++I)
	{
		UPDKeyHintWidget* Entry = KeyHintEntries[I];
		if (!Entry) continue;
		const bool bUsed = Data.KeyHints.IsValidIndex(I) && Data.KeyHints[I].Key.IsValid();
		PDRaidHUDUMG::Show(Entry, bUsed);
		if (bUsed) Entry->SetHint(Data.KeyHints[I].Key, Data.KeyHints[I].Label);
	}
}

void UPDRaidHUDWidget::RefreshBreathGauge(const UPDRaidHUDViewModel& Data, const bool bSpectating)
{
	UWidget* Gauge = BreathGauge.Get();
	if (!Gauge) return;
	const bool bVisible = !bSpectating && Data.bShowBreath;
	PDRaidHUDUMG::Show(Gauge, bVisible);
	if (!bVisible) return;
	const float Opacity = Data.bHoldingBreath ? 1.f : BreathIdleOpacity;
	if (!FMath::IsNearlyEqual(Gauge->GetRenderOpacity(), Opacity)) Gauge->SetRenderOpacity(Opacity);
	if (UPDProgressBar* Bar = BreathBar.Get()) Bar->SetPercent(Data.BreathLeft);
	if (UPDKeyHintWidget* Hint = BreathHint.Get())
	{
		Hint->SetHint(Data.BreathKey, UPDRaidHUDViewModel::Text(Data.bBreathExhausted ? TEXT("Hint.BreathExhausted") : TEXT("Hint.Breath")));
	}
}
