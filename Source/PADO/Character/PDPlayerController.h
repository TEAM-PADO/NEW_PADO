// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NPC/Service/Struct/PDServiceSaveNotification.h"
#include "GameFramework/PlayerController.h"
#include "Core/Profile/Struct/PDProfileCheckpoint.h"
#include "Core/Profile/Struct/PDProfileData.h"
#include "Core/Profile/Struct/PDProfileSaveResult.h"
#include "Core/Raid/Struct/PDRaidResultPresentation.h"
#include "Core/Station/Struct/PDRegionAccessResult.h"
#include "PDPlayerController.generated.h"

class ATPSCharacterBase;
class ALevelSequenceActor;
class UCommonActivatableWidget;
class UEnhancedInputComponent;
class UInputAction;
class UInputMappingContext;
class UPDInventoryCommandComponent;
class UPDServiceComponent;
class UPDMapPingComponent;
class APDPlayerState;
class UPDInventoryComponent;
class UPDProfileSubsystem;
class UPDSessionProfileSubsystem;
struct FInputActionValue;
struct FPDServiceCommittedSnapshot;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDInputRequestedSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPDStationRequestResult, FName, Request, bool, bSuccess, const FString&, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDStationRegionResult, const FPDRegionAccessResult&, Result);

/**
 * 플레이어 입력을 받아 지금 빙의한 ATPSCharacterBase에 의도로 전달한다.
 *
 * 입력 매핑과 바인딩은 컨트롤러가 갖는다. 몸이 바뀌어도(리스폰 등) 입력 설정은
 * 그대로 남는다. 캐릭터는 이동, 시점, 조준, 아이템 사용 같은 동작만 공개한다.
 */
UCLASS(Blueprintable)
class PADO_API APDPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	/** 서버가 정한 지역과 이번 준비 세대만 받아 소유 클라이언트의 필수 자원 로딩을 시작합니다. */
	UFUNCTION(Client, Reliable)
	void ClientPrepareRegionAssets(FGuid PreparationId, FName RegionId);
	/** 출격 전 자원 준비 실패를 코드형 GameFlow 결과로 알립니다. 저장·이탈 승인은 서버가 별도로 처리합니다. */
	UFUNCTION(Client, Reliable)
	void ClientRegionPreparationFailed(const FString& Error, bool bTimedOut);
	explicit APDPlayerController(const FObjectInitializer& ObjectInitializer);
	/** Shared menu entry; uses the same inventory opening/closing rules as the bound input. */
	void RequestToggleInventory();
	/** Open above an existing merchant without replacing/deactivating its screen. */
	void RequestOpenInventoryOverlay();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	/** 엔진이 Pawn·PlayerState를 파괴하기 전에 레이드 연결 종료 결과를 서버에 전달합니다. */
	virtual void Destroyed() override;
	/** 최종 시점이 몸 안쪽에 가까우면 이 화면에서만 몸과 부착 외형을 숨깁니다. */
	virtual void UpdateHiddenComponents(const FVector& ViewLocation, TSet<FPrimitiveComponentId>& HiddenComponents) override;

	/** 코어 GameMode가 참가 및 맵 도착 후 서버 프로필 초기화를 요청합니다. */
	void InitializeSessionProfile();
	/** 준비 판정과 소유자 UI가 사용할 서버 프로필 초기화 상태입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Profile")
	bool IsSessionProfileReady() const { return bSessionProfileReady; }
	/** 서버가 식별한 참가자 ID를 캐시 조회에 사용합니다. */
	FString GetSessionProfileParticipantId() const;
	/** 출격은 기존 저장 확인을 유지하고 레이드 귀환만 미완료 저장과 독립적으로 런타임을 보관합니다. */
	bool CaptureSessionProfile(FString& OutError, bool bForRaidReturn = false);
	/** 서버가 확정한 결과를 기존 개인 저장 경로로 전달합니다. */
	bool TrySaveProfileCheckpoint(FString& OutError, bool bRaidExtraction = false, bool bRaidResult = false);
	/** Server objective changes use the existing session cache/checkpoint path, independently of NPC requests. */
	void NotifyQuestProgressChanged();
	/** 레이드 서버가 발급한 출격 기록을 기존 저장 RPC와 완료 ACK로 연결합니다. */
	bool TrySaveRaidStartCheckpoint(const FGuid& RaidId, FString& OutError);
	/** 탈출 저장 RPC가 GameState 복제보다 먼저 도착해도 현재 레이드의 성공 판정을 유지합니다. */
	bool HasConfirmedRaidExtraction() const { return ConfirmedExtractionWorld.IsValid() && ConfirmedExtractionWorld.Get() == GetWorld(); }
	/** 선택한 로컬 프로필을 소유자 RPC로 제출합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile")
	void RequestSubmitProfile();
	/** 마지막 미완료 저장 결과를 같은 결과 ID로 재시도합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Profile")
	void RequestRetryProfileCheckpoint();

	/** UI와 개발 콘솔이 본인의 준비 또는 준비 취소를 서버에 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestSetStationReady(bool bReady);
	/** 검증된 문 상호작용의 본인 클라이언트에서 준비 화면만 연다. */
	UFUNCTION(Client, Reliable)
	void ClientOpenStationPreparation(class APDStationPreparationDoor* Door);

	/** 방장의 출격 승인을 서버에 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestStartStationRaid();

	/** UI가 선택한 ID만 전달합니다. 임의 맵 경로나 개인 해금 값은 받지 않습니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestSelectStationRegion(FName RegionId);

	/** 지역 선택 결과의 코드·미해금 대상 통지입니다. 확정 선택은 GameState 복제를 읽습니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Station")
	FPDStationRegionResult OnStationRegionResult;

	/** 표시한 투표의 ID를 그대로 전달하여 본인의 동의·반대를 요청합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestRespondStationExitVote(FGuid VoteId, bool bAgree);

	/** 호스트가 표시 중인 종료 투표를 취소합니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestCancelStationExitVote(FGuid VoteId);

	/** 호스트 종료 또는 본인 나가기를 요청합니다. 레이드에서는 거절됩니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestLeaveStation();

	/** 현재 맵의 서버 나가기를 요청합니다. 정거장은 투표, 레이드는 개인 실패·호스트 전체 종료입니다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|Session")
	void RequestLeaveSession();

	/** 최종 결과를 기존 비동기 저장 큐에 반영한 뒤 저장 완료를 기다리지 않고 메인 메뉴로 복귀합니다. */
	UFUNCTION(Client, Reliable)
	void ClientReturnToMainMenu(const FPDProfileCheckpoint& FinalCheckpoint, bool bApplyRaidLoss = false);

	UFUNCTION(Client, Reliable)
	void ClientNotifyRaidResult(bool bExtracted, bool bPartyResolved, bool bPlayExtractionCinematic);
	UFUNCTION(Client, Reliable)
	void ClientHoldRaidSpectatorView();
	bool IsPlayingRaidExtractionCinematic() const { return RaidExtractionCinematicTimeout.IsValid(); }
	/** 소유 클라이언트의 표시 확인이며 결과·물품·저장을 다시 적용하지 않습니다. */
	UFUNCTION(Server, Reliable)
	void ServerAcknowledgeRaidResult(FGuid ResultRaidId);
	/** 최종 보스 클리어 결과 확인 뒤 서버가 파티 전원에게 동시에 엔딩(영상 → 크레딧)을 시작시킵니다. */
	UFUNCTION(Client, Reliable)
	void ClientPlayRaidEnding(FGuid EndingRaidId);
	/** 본인 엔딩이 끝났거나 건너뛰었음을 알립니다. 전원이 끝나면 서버가 메인 메뉴 복귀를 시작합니다. */
	UFUNCTION(Server, Reliable)
	void ServerNotifyRaidEndingFinished(FGuid EndingRaidId);
	/** 서버가 확정한 표시 자료를 맵 이동 전 소유 클라이언트의 GameInstance에 보관합니다. */
	UFUNCTION(Client, Reliable)
	void ClientReceiveRaidResultPresentation(const FPDRaidResultPresentation& Result);
	UFUNCTION(Client, Reliable)
	void ClientReceiveRaidOutcomePreview(const FPDRaidResultPresentation& Result);
	/** 실제 새 레이드 시작 뒤 이전 결과를 다시 보여주지 않게 합니다. */
	UFUNCTION(Client, Reliable)
	void ClientClearRaidResultPresentation(FGuid NewRaidId);

	/** 요청자에게만 승인 또는 거절 사유를 통지합니다. 상태 표시는 GameState를 사용합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Station")
	FPDStationRequestResult OnStationRequestResult;

	UFUNCTION(BlueprintCallable, Category = "PADO|Station")
	void RequestStationClothing(const FPDClothingSelection& Selection);

	/** Broadcast before forwarding the interaction input to the character. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Input")
	FPDInputRequestedSignature OnInteractRequested;

	/** Broadcast before forwarding the attack input to the character. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Input")
	FPDInputRequestedSignature OnAttackRequested;

	/** Broadcast before forwarding the reload input to the character. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Input")
	FPDInputRequestedSignature OnReloadRequested;

	/** Broadcast before forwarding the drop input to the character. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Input")
	FPDInputRequestedSignature OnDropRequested;

	UFUNCTION(BlueprintPure, Category = "PADO|Input")
	UInputMappingContext* GetDefaultMappingContext() const { return DefaultMappingContext; }
	const UInputAction* GetInteractionAction() const { return InteractAction; }

	/** 지금 빙의한 플레이어 캐릭터다. 다른 Pawn이면 null이다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Input")
	ATPSCharacterBase* GetTPSCharacter() const;

	/** 인벤토리 조작 요청을 서버로 보내는 컴포넌트다. 인벤토리 자체는 PlayerState에 있다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Inventory")
	UPDInventoryCommandComponent* GetInventoryCommandComponent() const { return InventoryCommands; }

    /** 빈사 진입 시 메뉴 입력 모드를 닫아 시점 회전을 되살린다. */
    void CloseInventoryForIncapacitation();

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel) override;
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;
	virtual void ClientSetViewTarget_Implementation(AActor* Target, FViewTargetTransitionParams TransitionParams) override;
	/** 레이드 관전은 동료 시점만 사용하며 자유 이동용 SpectatorPawn을 생성하지 않습니다. */
	virtual ASpectatorPawn* SpawnSpectatorPawn() override;
	/** 늦게 도착한 Pawn 초기화가 서버에서 지정한 레이드 관전 대상을 덮어쓰지 않게 합니다. */
	virtual void AutoManageActiveCameraTarget(AActor* SuggestedTarget) override;

	/** Priority used when registering the player mapping context with Enhanced Input. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input")
	int32 DefaultMappingPriority = 0;

	/** 게임패드 시점 입력에 곱하는 회전 속도다(초당 각도). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (ClampMin = "0"))
	float GamepadLookRate = 120.0f;

	/**
	 * 몸의 캡슐 바깥에서도 메시를 숨길 여유 거리(cm). 0 이상이며 클수록 일찍 숨깁니다.
	 * 컨트롤러 블루프린트 클래스 기본값에서 조절하고 컴파일 후 새 플레이에 반영합니다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Camera", meta = (ClampMin = "0.0", Units = "cm", DisplayName = "몸 숨김 여유 거리 (CameraBodyHidePadding)"))
	float CameraBodyHidePadding = 15.0f;

	/**
	 * 숨긴 뒤 다시 표시하기까지의 추가 거리(cm). 0 이상이며 클수록 경계의 깜빡임을 줄입니다.
	 * 컨트롤러 블루프린트 클래스 기본값에서 조절하고 컴파일 후 새 플레이에 반영합니다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Camera", meta = (ClampMin = "0.0", Units = "cm", DisplayName = "몸 표시 복귀 여유 거리 (CameraBodyShowHysteresis)"))
	float CameraBodyShowHysteresis = 10.0f;

private:
	/** 화면별 판정 상태만 보관합니다. 대상 전환·파괴 시 이전 몸의 숨김은 이어지지 않습니다. */
	TWeakObjectPtr<ATPSCharacterBase> CameraHiddenCharacter;

	/** 다른 출격·월드의 응답을 현재 준비 완료로 취급하지 않도록 로컬 요청을 분리합니다. */
	FGuid ServerRegionPreparationId;
	FGuid LocalRegionAssetRequestId;
	TWeakObjectPtr<UWorld> RegionPreparationWorld;
	FTimerHandle RegionPreparationTimer;
	/** 실제 로딩 대기 중에만 조회하며 완료·실패·EndPlay에서 타이머를 해제합니다. */
	void PollRegionAssetPreparation();
	/** 클라이언트가 참가자 ID나 에셋 경로를 지정하지 않으며 RPC 소유권으로 응답자를 판별합니다. */
	UFUNCTION(Server, Reliable)
	void ServerRegionAssetsPrepared(FGuid PreparationId, bool bSuccess, const FString& Error);
	friend class FPDRaidDepartureTest;
	friend class FPDRaidSpectatingTest;
	friend class FPDNPCProfileLinkTest;
	friend class FPDStationRegionsTest;
	/** NPC 내부 이벤트를 현재 Controller의 서버 프로필로 연결하며 맵 종료 시 구독을 해제합니다. */
	FDelegateHandle NPCProgressCommittedHandle;
	TWeakObjectPtr<UPDSessionProfileSubsystem> NPCProfileSubsystem;
	FTimerHandle ProfileInitializationFailureTimer;
	/** 같은 틱에 바뀐 여러 결과를 한 번에 보고해 Reliable RPC가 결과 수만큼 몰리지 않게 합니다. */
	FTimerHandle NPCFileStateReportTimer;
	/** Coalesces station progress only; raid progress is included in result/exit checkpoints. */
	FTimerHandle QuestProgressSaveTimer;
	bool bQuestProgressSavePending = false;
	void FlushQuestProgressSave();
	bool bProfileInitializationFailed = false;
	/** 최초 제출·맵 복원이 같은 NPC 구독과 복원 조율 진입점을 사용합니다. */
	bool InitializeNPCSessionProfile(UPDSessionProfileSubsystem* Profiles, const FPDProfileData* Submitted, FString& OutError);
	/** NPC가 확정한 사본만 서버 캐시에 접수하며 거래나 파일 저장을 다시 실행하지 않습니다. */
	void HandleNPCProgressCommitted(const FPDServiceCommittedSnapshot& Snapshot);
	/** 로컬 파일 추적 상태를 소유자 RPC로 현재 서버에 전달합니다. */
	UFUNCTION()
	void HandleNPCFileSaveStateChanged(const FPDServiceSaveNotification& Notification);
	/** 새 복원 문맥의 최근 접수를 소유자 캐시에 동기화합니다. 파일 저장은 시작하지 않습니다. */
	UFUNCTION(Client, Reliable)
	void ClientSyncNPCProfileReceipts(FGuid SessionId, const TArray<FPDServiceCheckpointReceipt>& Receipts);
	/** 참가자 ID는 인자로 받지 않고 이 Controller의 서버 식별자만 사용합니다. */
	UFUNCTION(Server, Reliable)
	void ServerNPCFileSaveStates(const TArray<FPDServiceSaveNotification>& Notifications);
	/** 부분 적용은 성공으로 표시하거나 저장하지 않고 NPC·준비를 차단한 뒤 입장을 중단합니다. */
	void FailSessionProfileInitialization(const FString& Error);
	/** 부분 복원 상태를 저장하지 않고 소유자 실패 통지와 기존 메뉴 복귀를 연결합니다. */
	UFUNCTION(Client, Reliable)
	void ClientProfileInitializationFailed(const FString& Error);
	/** 저장 연결과 요청 추적은 Controller 수명으로 관리합니다. 영구 데이터는 서브시스템에 둡니다. */
	FString ProfileParticipantId;
	/** 소유자에게 서버가 탈출 결과를 전달한 월드입니다. 다음 레이드 월드에는 적용하지 않습니다. */
	TWeakObjectPtr<UWorld> ConfirmedExtractionWorld;
	FGuid ProfileSessionId;
	FGuid PendingProfileResultId;
	int64 PendingProfileRequestId = 0;
	FGuid PendingClothingCheckpointId;
	bool bIssuingProfileSave = false;
	bool bProfileSubmissionAccepted = false;
	TOptional<FPDProfileSaveResult> ImmediateProfileSaveResult;
	UPROPERTY(Replicated)
	bool bSessionProfileReady = false;
	void SetSessionProfileReady(bool bReady);
	/** 기존 개인 인벤토리와 로컬·서버 저장 서브시스템을 조회합니다. */
	UPDInventoryComponent* GetProfileInventory() const;
	UPDProfileSubsystem* GetLocalProfileSubsystem() const;
	UPDSessionProfileSubsystem* GetServerProfileSubsystem() const;
	/** 저장 완료 Delegate를 중복 없이 연결하고 EndPlay에서 해제합니다. */
	void BindProfileCallbacks();
	void UnbindProfileCallbacks();
	UFUNCTION()
	void HandleProfileSaveComplete(const FPDProfileSaveResult& Result);
	UFUNCTION()
	void HandleProfileLoadComplete(bool bSuccess, const FString& Error);

	/** RPC 소유권으로 요청자를 식별하고 기존 코어 검증·저장 API를 호출합니다. */
	UFUNCTION(Server, Reliable)
	void ServerRequestProfileSubmission();
	UFUNCTION(Client, Reliable)
	void ClientRequestProfileSubmission(FGuid SessionId);
	UFUNCTION(Server, Reliable)
	void ServerSubmitProfile(const FPDProfileData& Submitted);
	UFUNCTION(Client, Reliable)
	void ClientProfileSubmissionResult(bool bSuccess, const FString& Error);
	UFUNCTION(Client, Reliable)
	void ClientSaveProfileCheckpoint(const FPDProfileCheckpoint& Checkpoint, bool bRaidExtraction = false);
	UFUNCTION(Server, Reliable)
	void ServerProfileCheckpointSaved(FGuid ResultId, bool bSuccess, int64 ProfileRevision, const FString& Error);
	UFUNCTION(Server, Reliable)
	void ServerRetryProfileCheckpoint();

	UFUNCTION(Server, Reliable)
	void ServerSetStationClothing(const FPDClothingSelection& Selection);

	/** RPC 소유권으로 요청자를 결정하며 외부 플레이어 식별자를 받지 않습니다. */
	UFUNCTION(Server, Reliable)
	void ServerSetStationReady(bool bReady);

	UFUNCTION(Server, Reliable)
	void ServerStartStationRaid();

	UFUNCTION(Server, Reliable)
	void ServerSelectStationRegion(FName RegionId);

	UFUNCTION(Client, Reliable)
	void ClientStationRegionResult(const FPDRegionAccessResult& Result);

	UFUNCTION(Server, Reliable)
	void ServerRespondStationExitVote(FGuid VoteId, bool bAgree);
	UFUNCTION(Server, Reliable)
	void ServerCancelStationExitVote(FGuid VoteId);
	UFUNCTION(Server, Reliable)
	void ServerLeaveStation();

	/** 소유 Controller의 참가 정보로 레이드 나가기 권한을 검증합니다. */
	UFUNCTION(Server, Reliable)
	void ServerLeaveRaid();

	UFUNCTION(Client, Reliable)
	void ClientStationRequestResult(FName Request, bool bSuccess, const FString& Reason);

	void AddDefaultMappingContext();
	void RemoveDefaultMappingContext();

	void HandleMove(const FInputActionValue& Value);
	void HandleLook(const FInputActionValue& Value);
	void HandleGamepadLook(const FInputActionValue& Value);
	void HandleJumpStarted();
	void HandleJumpCompleted();
	void HandleSprint(const FInputActionValue& Value);
	void HandleSprintCompleted();
	void HandleWalk(const FInputActionValue& Value);
	void HandleWalkCompleted();
	void HandleCrouch();
	void HandleInteract();
    void HandleInteractReleased();
	/** 레이드 관전 중에만 기존 공격·조준 입력을 동료 대상 전환으로 해석합니다. */
	bool IsRaidSpectating() const;
	void ShowRaidResult(bool bExtracted, bool bPartyResolved);
	bool TryPlayRaidExtractionCinematic(bool bPartyResolved);
	UFUNCTION()
	void FinishRaidExtractionCinematic();
	void ClearRaidExtractionCinematic();
	TWeakObjectPtr<ALevelSequenceActor> RaidExtractionSequence;
	TOptional<TWeakObjectPtr<AActor>> RaidCinematicSpectatorTarget;
	FTimerHandle RaidExtractionCinematicTimeout;
	bool bRaidCinematicPartyResolved = false;
	void HandleAttackStarted();
	void HandleAttackCompleted();
	void HandleReload();
	void HandleFlashlight();
	void HandleToggleIndoorCamera();
	/** 실내 고정 뷰 체험용 키를 애셋 없이 등록한다. Shipping 빌드에서는 등록하지 않는다. */
	void SetupIndoorCameraToggle(UEnhancedInputComponent& EnhancedInputComponent);
	void HandleDrop();
	void HandleAimHoldTriggered();
	void HandleAimHoldCompleted();
	void HandleAimToggle();
	void HandleEquipmentSlot1();
	void HandleEquipmentSlot2();
	void HandleInventoryToggle();

	/** 인벤토리 화면을 GameMenu 레이어에 연다. 열 때 진행 중인 시간 행동은 끝난다. */
	void OpenInventoryScreen(bool bOverMenu = false);

	UFUNCTION()
	void HandleOpenedContainerChanged();
	void HandleQuickslot(int32 Quickslot);
	void HandleTeammateUse();
	void HandleCharacterAbilityPressed();
	void HandleCharacterAbilityReleased();

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> LookAction;

	/** 선택 입력이다. 값에 GamepadLookRate와 프레임 시간을 곱해 시점을 돌린다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> GamepadLookAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> SprintAction;

	/** 선택 입력이다. 누르는 동안 걷기 의도다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> WalkAction;

	/** 선택 입력이다. 누르는 동안 앉는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> CrouchAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> InteractAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> AttackAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> ReloadAction;

	/** One toggle per press. Uses the player mapping context, including user key remapping. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> FlashlightAction;

	/** 체험용으로 실행 중에 만드는 입력이다. 채택하면 입력 애셋과 IMC_PADOPlayer로 옮긴다. */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IndoorCameraAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> IndoorCameraMappingContext;

	/** 선택 입력이다. 비워 두면 드롭 조작을 바인딩하지 않고 나머지 입력은 정상 동작한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> DropAction;

	/** 선택 입력이다. Hold 트리거를 붙여 견착에 사용한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> AimHoldAction;

	/** 선택 입력이다. Tap 트리거를 붙여 조준 토글에 사용한다. Hold와 임계 시간을 맞춘다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> AimToggleAction;

	/** 선택 입력이다. 첫 번째 장착칸의 무기를 손에 든다(1번 키). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> EquipmentSlot1Action;

	/** 선택 입력이다. 두 번째 장착칸의 무기를 손에 든다(2번 키). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> EquipmentSlot2Action;

	/**
	 * 선택 입력이다. 인벤토리 화면을 연다(Tab·I). 화면이 열려 있는 동안은 메뉴 입력 모드라
	 * 이 입력이 오지 않으므로, 닫기는 화면이 같은 키를 직접 받아 처리한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> InventoryToggleAction;

	/**
	 * 선택 입력이다. 퀵슬롯 3~6번 순서로 넣는다. 누르면(Started) 그 칸의 아이템을 손에 든다.
	 * 인벤토리 화면이 열린 동안은 메뉴 입력 모드라 오지 않고, 화면이 같은 키를 등록으로 받는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TArray<TObjectPtr<UInputAction>> QuickslotActions;

	/**
	 * 선택 입력이다. 손에 든 아이템을 화면 중앙의 동료에게 쓴다(회복품 우클릭, Started).
	 * 조준과 같은 키다. 퀵슬롯 아이템을 든 동안은 조준하지 않으므로 겹치지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> TeammateUseAction;

	/** 선택 입력이다. 조종하는 캐릭터의 고유 능력을 쓴다(Started 누름, Completed 뗌). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PADO|Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> CharacterAbilityAction;

	/** 열어 둔 인벤토리 화면이다. 닫히면 레이어가 놓아 준다. */
	TWeakObjectPtr<UCommonActivatableWidget> InventoryScreen;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Inventory", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPDInventoryCommandComponent> InventoryCommands;

	/** NPC service transport; no profile or inventory ownership changes. */
	UPROPERTY(VisibleAnywhere, Category = "PADO|NPC")
	TObjectPtr<UPDServiceComponent> NPCServices;

	/** Map ping requests (UI 문서 §11); pings themselves live in APDMapPingState. */
	UPROPERTY(VisibleAnywhere, Category = "PADO|Map")
	TObjectPtr<UPDMapPingComponent> MapPings;

	bool bDefaultMappingContextAdded = false;
};
