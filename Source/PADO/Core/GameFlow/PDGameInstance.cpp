#include "Core/GameFlow/PDGameInstance.h"
#include "Core/Session/PDOnlineSession.h"
#include "PADO.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void UPDGameInstance::Init()
{
	const FString Sanitized = RemoveExternalJoinArguments(FCommandLine::Get());
	if (Sanitized != FCommandLine::Get())
	{
		/** OSS가 먼저 보관한 초대는 세션 서브시스템에서 무시하고, 엔진의 잘못된 시작 맵 해석도 막습니다. */
		FCommandLine::Set(*Sanitized);
		UE_LOG(LogPDSession, Display, TEXT("PD.Session.ExternalJoin: removed Steam startup join arguments. In-game room browsing remains available."));
	}
	Super::Init();
}

FString UPDGameInstance::RemoveExternalJoinArguments(const TCHAR* CommandLine)
{
	const TCHAR* Cursor = CommandLine;
	FString Result;
	bool bRemoved = false;
	while (*Cursor)
	{
		const TCHAR* Start = Cursor;
		const FString Token = FParse::Token(Cursor, false);
		const bool bSeparateValue = Token.Equals(TEXT("+connect_lobby"), ESearchCase::IgnoreCase)
			|| Token.Equals(TEXT("+connect"), ESearchCase::IgnoreCase)
			|| Token.Equals(TEXT("-SteamConnectIP"), ESearchCase::IgnoreCase);
		const bool bInlineValue = Token.StartsWith(TEXT("+connect_lobby="), ESearchCase::IgnoreCase)
			|| Token.StartsWith(TEXT("+connect="), ESearchCase::IgnoreCase)
			|| Token.StartsWith(TEXT("-SteamConnectIP="), ESearchCase::IgnoreCase);
		if (bSeparateValue || bInlineValue)
		{
			bRemoved = true;
			if (bSeparateValue)
			{
				const TCHAR* ValueEnd = Cursor;
				const FString Value = FParse::Token(ValueEnd, false);
				/** 값이 빠진 잘못된 요청 때문에 다음 정상 옵션까지 지우지 않습니다. */
				if (!Value.IsEmpty() && !Value.StartsWith(TEXT("-")) && !Value.StartsWith(TEXT("+")))
				{
					Cursor = ValueEnd;
				}
			}
			continue;
		}
		/** 따옴표로 끝난 앞 인자와 다음 정상 옵션 사이의 구분자가 제거됐다면 한 칸을 복구합니다. */
		if (bRemoved && !Result.IsEmpty() && !FChar::IsWhitespace(Result[Result.Len() - 1]) && !FChar::IsWhitespace(*Start))
		{
			Result += TEXT(" ");
		}
		Result.AppendChars(Start, static_cast<int32>(Cursor - Start));
	}
	return bRemoved ? Result.TrimStartAndEnd() : FString(CommandLine);
}

TSubclassOf<UOnlineSession> UPDGameInstance::GetOnlineSessionClass()
{
	return UPDOnlineSession::StaticClass();
}
