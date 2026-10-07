#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "PDStationGameMode.generated.h"

/** 정거장 입장 검증과 이후 정거장 서버 규칙을 담당하는 GameMode입니다. */
UCLASS()
class PADO_API APDStationGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	/** 정거장이 플레이어 입장만으로 자동 매치를 시작하지 않도록 초기화합니다. */
	APDStationGameMode();

	/** 비밀번호, 세션 정원, 신규 참가 허용 상태를 서버에서 검증합니다. */
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;

	/** 호스트의 게임 시작 흐름에서 호출해 신규 참가 허용 여부를 갱신합니다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PADO|Station")
	void SetNewPlayerAdmissionOpen(bool bInNewPlayerAdmissionOpen);

	/** 현재 서버가 신규 플레이어 입장을 허용하는지 반환합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool IsNewPlayerAdmissionOpen() const { return bNewPlayerAdmissionOpen; }

private:
	struct FPasswordAttemptState
	{
		int32 FailureCount = 0;
		FDateTime RetryAllowedAt;
	};

	TMap<FString, FPasswordAttemptState> PasswordAttemptsBySteamId;
	bool bNewPlayerAdmissionOpen = true;

	bool IsRetryBlocked(const FString& SteamId, const FDateTime& Now) const;
	void RegisterPasswordFailure(const FString& SteamId, const FDateTime& Now);
};
