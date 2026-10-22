#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "Core/Profile/Struct/PDProfileCheckpoint.h"
#include "Core/Station/Enum/PDStationExitVoteState.h"
#include "Core/Station/Struct/PDRegionAccessResult.h"
#include "PDStationGameMode.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDStationRaidStartApproved);
class UPDServiceComponent;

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
	/** 사전 승인이 겹쳐도 실제 Controller 생성 직전에 정원과 합류 마감을 다시 검사합니다. */
	virtual APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
		const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void InitGameState() override;
	virtual void PostSeamlessTravel() override;
	virtual void HandleSeamlessTravelPlayer(AController*& Controller) override;
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 소유자 RPC가 전달한 지역 ID만 받으며 해금·제공·방장 권한은 서버에서 다시 확인합니다. */
	FPDRegionAccessResult TrySelectRegion(APlayerController* Requester, FName RegionId);
	/** 현재 명단의 기존 NPC API로 판정합니다. UI는 복제된 Regions를 읽습니다. */
	FPDRegionAccessResult CheckRegionAccess(FName RegionId) const;
	/** 프로필 준비·NPC 해금 변경 시에만 목록을 재평가하고 변경분만 복제합니다. */
	void RefreshRegionAccess();
	/** 선택 지역과 전원 입장 조건을 재검사해 서버 이동에 사용할 맵을 반환합니다. */
	bool GetSelectedRaidMap(FString& OutMap, FString& OutError) const;

	/** 이동 실패 시 정거장 준비를 초기화하고 재시도를 허용합니다. */
	void RestoreAfterTravelFailure();

	/** 승인된 출격의 실제 맵 이동 단계를 복제합니다. */
	void MarkTravelToRaid();

	/** 소유 컨트롤러의 서버 RPC에서 호출하며 본인 준비 상태만 변경합니다. */
	bool TrySetPlayerReady(APlayerController* Requester, bool bReady, FString& OutError);
	/** 복원 실패자는 기존 나가기 상태로 조작을 차단합니다. 부분 복원 물품으로 종료 저장을 만들지 않습니다. */
	void RejectProfileInitialization(APlayerController* Requester);

	/** 전원 준비와 호스트 권한을 검사한 뒤 합류를 마감하고 GameFlow에 이동을 요청합니다. */
	bool TryApproveRaidStart(APlayerController* Requester, FString& OutError);

	/** 일반 참가자는 개인 이탈, 호스트는 종료 투표를 시작합니다. */
	bool TryLeaveStation(APlayerController* Requester, FString& OutError);
	/** 소유자의 현재 투표 응답만 반영합니다. 이전 투표 응답은 거절하고 반대는 즉시 부결시킵니다. */
	bool TryRespondExitVote(APlayerController* Requester, FGuid VoteId, bool bAgree, FString& OutError);
	/** 호스트만 현재 투표를 취소할 수 있습니다. */
	bool TryCancelExitVote(APlayerController* Requester, FGuid VoteId, FString& OutError);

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
	friend class FPDStationRegionsTest;
	/** 참가자·선택 지역이 바뀌면 전원 준비를 해제합니다. 최신 기획은 신규 합류 시 준비 유지 규칙을 대체합니다. */
	void ResetStationReady();
	void HandleRegionUnlocksChanged(UPDServiceComponent& Services);
	TMap<TWeakObjectPtr<UPDServiceComponent>, FDelegateHandle> RegionUnlockHandles;
	friend class FPDSessionCapacityTest;
	friend class FPDStationRegionUITest;
	/** PreLogin과 Login이 현재 정거장 단계·활성 세션·실제 접속 인원 검사를 공유합니다. */
	bool ValidatePlayerAdmission(FString& OutError) const;
	/** 실제 접속 중인 Controller와 방 정원을 비교하며 로비 잔여 좌석은 읽지 않습니다. */
	bool ValidatePlayerCapacity(int32 Maximum, FString& OutError) const;
	friend class FPDStationExitVoteRulesTest;
	friend class FPDStationExitVoteBoundaryTest;
	/** 클라이언트가 호스트 여부를 지정하지 못하도록 서버에서만 식별합니다. */
	TWeakObjectPtr<APlayerController> HostController;
	bool bNewPlayerAdmissionOpen = true;
	bool bSeamlessPlayersInitialized = false;
	/** 일반 입장과 Seamless 복귀 모두 같은 참가자 등록을 사용합니다. */
	void RegisterStationParticipant(APlayerController* NewPlayer);
	/** 종료 시 확정한 스냅샷과 복귀 통지 여부입니다. 저장 성공 대기는 하지 않습니다. */
	struct FExitProgress
	{
		FPDProfileCheckpoint FinalCheckpoint;
		bool bReturnIssued = false;
	};
	TMap<TWeakObjectPtr<APlayerController>, FExitProgress> Exits;
	/** 최종 스냅샷을 전달하며 호스트는 원격 참가자의 실제 Logout까지 연결을 유지합니다. */
	void AdvanceStationExits();
	/** 요청자가 열린 정거장의 현재 참가자인지 확인하는 공통 검사입니다. */
	bool ValidateExitRequester(APlayerController* Requester, FString& OutError) const;
	/** 투표를 시작하며 호스트의 동의를 자동 반영합니다. */
	bool BeginExitVote(FString& OutError);
	/** 투표 ID·서버 만료 시각을 검사하고 반대·전원 동의를 판정합니다. */
	void AdvanceExitVote();
	/** 취소 사유를 복제하고 필요한 경우 재요청 제한 시각을 설정합니다. */
	void EndExitVote(EPDStationExitVoteState Reason, bool bApplyCooldown);
	/** 전원 동의 후 기존 개인 복귀 경로로 전체 종료를 시작합니다. */
	void BeginStationExit(APlayerController* Requester, bool bWholeParty);

};
