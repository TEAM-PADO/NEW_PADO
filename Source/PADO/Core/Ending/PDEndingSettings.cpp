#include "Core/Ending/PDEndingSettings.h"

#include "Engine/DataTable.h"
#include "MediaSource.h"

UPDEndingSettings::UPDEndingSettings()
{
	EndingMovie = TSoftObjectPtr<UMediaSource>(FSoftObjectPath(TEXT("/Game/Movies/FMS_Octo_Ending.FMS_Octo_Ending")));
	CreditsMovie = TSoftObjectPtr<UMediaSource>(FSoftObjectPath(TEXT("/Game/Movies/FMS_Ending_Credits.FMS_Ending_Credits")));
	CreditsTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/PADO/Data/Ending/DT_EndingCredits.DT_EndingCredits")));
}

void UPDEndingSettings::LoadCreditLines(TArray<FPDCreditLine>& OutLines) const
{
	OutLines.Reset();
	const UDataTable* Table = CreditsTable.IsNull() ? nullptr : CreditsTable.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != FPDCreditLine::StaticStruct())
	{
		return;
	}
	bool bHasText = false;
	Table->ForeachRow<FPDCreditLine>(TEXT("PDEndingCredits"), [&OutLines, &bHasText](const FName&, const FPDCreditLine& Line)
	{
		if (Line.Style == EPDCreditLineStyle::Spacer || !Line.Text.IsEmptyOrWhitespace())
		{
			OutLines.Add(Line);
			bHasText |= Line.Style != EPDCreditLineStyle::Spacer;
		}
	});
	/** 빈 줄만 있는 테이블은 내용이 없는 것으로 보고 크레딧을 건너뜁니다. */
	if (!bHasText)
	{
		OutLines.Reset();
	}
}
