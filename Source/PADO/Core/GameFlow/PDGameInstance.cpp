#include "Core/GameFlow/PDGameInstance.h"
#include "Core/Session/PDOnlineSession.h"

TSubclassOf<UOnlineSession> UPDGameInstance::GetOnlineSessionClass()
{
	return UPDOnlineSession::StaticClass();
}
