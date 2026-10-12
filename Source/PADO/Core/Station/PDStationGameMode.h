#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "PDStationGameMode.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDStationRaidStartApproved);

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
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void InitGameState() override;
	virtual void PostSeamlessTravel() override;
	virtual void HandleSeamlessTravelPlayer(AController*& Controller) override;
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 이동 실패 시 정거장 준비를 초기화하고 재시도를 허용합니다. */
	void RestoreAfterTravelFailure();

	/** 승인된 출격의 실제 맵 이동 단계를 복제합니다. */
	void MarkTravelToRaid();

	/** 소유 컨트롤러의 서버 RPC에서 호출하며 본인 준비 상태만 변경합니다. */
	bool TrySetPlayerReady(APlayerController* Requester, bool bReady, FString& OutError);

	/** 전원 준비와 호스트 권한을 검사한 뒤 합류를 마감하고 GameFlow에 이동을 요청합니다. */
	bool TryApproveRaidStart(APlayerController* Requester, FString& OutError);

	/** 본인의 교환 완료만 확인합니다. 취소 정책은 후속 합의 대상입니다. */
	bool TryConfirmExchange(APlayerController* Requester, FString& OutError);
	/** 일반 참가자는 본인 이탈, 호스트는 전원 완료 후 전체 종료를 요청합니다. */
	bool TryLeaveStation(APlayerController* Requester, FString& OutError);

	/** 서버 GameFlow가 다음 단계의 맵 이동을 연결할 승인 알림입니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Station")
	FPDStationRaidStartApproved OnRaidStartApproved;

	/** 호스트의 게임 시작 흐름에서 호출해 신규 참가 허용 여부를 갱신합니다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "PADO|Station")
	void SetNewPlayerAdmissionOpen(bool bInNewPlayerAdmissionOpen);

	/** 현재 서버가 신규 플레이어 입장을 허용하는지 반환합니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Station")
	bool IsNewPlayerAdmissionOpen() const { return bNewPlayerAdmissionOpen; }

private:
	/** 클라이언트가 호스트 여부를 지정하지 못하도록 서버에서만 식별합니다. */
	TWeakObjectPtr<APlayerController> HostController;
	bool bNewPlayerAdmissionOpen = true;
	bool bSeamlessPlayersInitialized = false;
	/** 일반 입장과 Seamless 복귀 모두 같은 참가자 등록을 사용합니다. */
	void RegisterStationParticipant(APlayerController* NewPlayer);
	/** 현재 종료에 필요한 최종 저장 결과만 완료로 인정합니다. */
	struct FExitProgress
	{
		FGuid FinalResultId;
		bool bReturnIssued = false;
		bool bCreationFailed = false;
	};
	TMap<TWeakObjectPtr<APlayerController>, FExitProgress> Exits;
	bool bClosingInterrupted = false;
	/** 저장 확인 후 원격 참가자부터 복귀시키며, 호스트는 실제 Logout까지 유지합니다. */
	void AdvanceStationExits();

};
