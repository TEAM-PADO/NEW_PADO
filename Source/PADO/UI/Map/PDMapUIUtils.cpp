// Copyright PADO. All Rights Reserved.
#include "UI/Map/PDMapUIUtils.h"

#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/Struct/PDRaidParticipant.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "UI/PDUISettings.h"

FLinearColor PDMapUI::PingColor(const UWorld* World, const APlayerState* Owner)
{
	const TArray<FLinearColor>& Colors = GetDefault<UPDUISettings>()->MapPingColors;
	if (Colors.IsEmpty()) return FLinearColor::White;
	const APDRaidGameState* Raid = World ? World->GetGameState<APDRaidGameState>() : nullptr;
	int32 Index = Raid ? Raid->GetRaidParticipants().IndexOfByPredicate(
		[Owner](const FPDRaidParticipant& Participant) { return Participant.PlayerState == Owner; }) : INDEX_NONE;
	if (const auto* Station = World ? World->GetGameState<APDStationGameState>() : nullptr)
	{
		// 화면에서 본인을 마지막 줄로 옮겨도 서버 명단 기준 색은 같다.
		Index = Station->GetStationSnapshot().Participants.IndexOfByPredicate(
			[Owner](const FPDStationParticipant& Participant) { return Participant.PlayerState == Owner; });
	}
	return Colors[FMath::Max(Index, 0) % Colors.Num()];
}

FText PDMapUI::Initial(const APlayerState* Owner)
{
	const FString Name = Owner ? Owner->GetPlayerName().TrimStartAndEnd() : FString();
	return FText::FromString(Name.IsEmpty() ? TEXT("?") : Name.Left(1).ToUpper());
}

void PDMapUI::BearingTo(const FVector& From, const float Yaw, const FVector& To, float& OutOffset, float& OutMeters)
{
	const FVector2D Delta(To.X - From.X, To.Y - From.Y);
	OutMeters = Delta.Size() / 100.f;
	const float Bearing = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
	OutOffset = FRotator::NormalizeAxis(Bearing - Yaw);
}

FText PDMapUI::DistanceText(const float Meters)
{
	const int32 Rounded = Meters < 10.f ? FMath::RoundToInt(Meters) : FMath::RoundToInt(Meters / 10.f) * 10;
	return FText::Format(Text(TEXT("Map.Distance")), FText::AsNumber(Rounded));
}

FText PDMapUI::Text(const TCHAR* Key)
{
	return FText::FromStringTable(TEXT("/Game/PADO/UI/Localization/ST_Map.ST_Map"), Key, EStringTableLoadingPolicy::FindOrFullyLoad);
}
