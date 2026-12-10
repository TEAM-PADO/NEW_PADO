#pragma once

#include "CoreMinimal.h"
#include "Components/SlateWrapperTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "UI/Common/Struct/PDConfirmDialogArgs.h"
#include "UI/Enum/PDUILayer.h"
#include "UI/NPC/Widget/PDNPCMenuBookmark.h"
#include "PDUISubsystem.generated.h"

class APDPlayerController;
class APDRaidGameState;
class APlayerController;
class UPDGameFlowSubsystem;
class UCommonActivatableWidget;
class UPDConfirmDialogWidget;
class UInputMappingContext;
class UPDPrimaryLayoutWidget;
class UPDRaidResultWidget;
class UPDRaidEndWidget;
enum class EPDRaidEndScreen : uint8;
class UPDViewModelBase;
class IInputProcessor;
struct FPDSessionOperationResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameExitRequested, bool, bQuitApplication);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameExitFailed, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPDStationExitVoteStarted);

/**
 * Entry point of the UI for one local player.
 * Creates the primary layout once the player controller is set, keeps the UI input mapping applied,
 * and owns the viewmodels shared by this player's widgets. Client-local; nothing here replicates.
 */
UCLASS()
class PADO_API UPDUISubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;

	/** Creates a widget of the class on top of the layer. Returns null until the layout exists. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI", meta = (DeterminesOutputType = "WidgetClass"))
	UCommonActivatableWidget* PushWidgetToLayer(EPDUILayer Layer, TSubclassOf<UCommonActivatableWidget> WidgetClass);

	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	void RemoveWidget(UCommonActivatableWidget* Widget);

	/** Opens settings on the gameplay menu layer; existing menus keep their own Back handling. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	bool OpenGameMenu();
	/** Read-only roster and settings overlay preserve the active station/NPC screen beneath them. */
	bool OpenStationParty();
	bool OpenStationOutfit(TSubclassOf<class UPDStationOutfitWidget> Class);
	bool OpenStationSettings();
	/** Opens destination selection from the station home UI. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	bool OpenStationPreparation();
	bool OpenStationLoadoutReview(class UPDStationPrepWidget* Source = nullptr, bool bReadyStep = true);
	/** Temporarily overlays inventory while preserving the merchant screen and its state. */
	bool OpenInventoryFromStationService(class UPDNPCTradeWidget& Screen);
	void OpenStationQuest(FName NpcId,FName QuestId=NAME_None);
	UFUNCTION(BlueprintCallable, Category="PADO|UI") bool OpenJournal(FName FocusRecord = NAME_None);
	bool HandleJournalShortcut(FKey Key);
	/** Hides the transient quest acceptance or completion notice. */
	bool DismissQuestNotice();

	bool IsGameplayWorld() const;
	/** HUD 이외 레이어에 열린 창이 있는지다. 새 창을 열거나 월드 안내를 숨길 때 쓴다. */
	bool IsWindowOpen() const;
	/** 전체 메뉴(Menu·Overlay·Modal 레이어: ESC·설정·지도·확인창 등)가 열려 있는지다. 가방 같은 플레이 중 창(GameMenu)은 세지 않는다. */
	bool IsFullMenuOpen() const;
	/** HUD 목록은 게임 입력을 유지한다. Esc는 목록 하나를 닫고 같은 입력으로 메뉴를 열지 않는다. */
	bool HandleRaidHUDKey(FKey Key);
	/** 탄종 키를 뗐을 때다. 짧게 눌렀으면 다음 탄종으로 바로 바꾸고, 길게 눌러 연 목록이면 고른 탄종을 확정한다. */
	bool HandleRaidHUDKeyUp(FKey Key);
	/** 탄종 키를 누르고 있는 시간이 길게 누르기 기준을 넘으면 탄종 목록을 연다. 입력 처리기 Tick에서 부른다. */
	void TickRaidHUDKeyHold(bool bViewportFocused);
	bool HandleRaidHUDWheel(float Delta);
	void CancelRaidHUDLists();
	bool NotifyDamageDirection(const FVector2D& WorldDirection);
	/** 나를 맞힌 적을 레이드 HUD에 잠깐 표시한다. 레이드 HUD가 없으면 false다. */
	bool NotifyAttacker(const AActor* Attacker);
	/** 정거장 맵인지다. 정거장 나가기는 네트워크 코어의 저장·개인 거점 복귀 흐름(RequestLeaveStation)을 쓴다. */
	bool IsInStation() const;
	/** 이미 만든 정거장 뷰모델이다. 정거장 HUD가 만들므로 정거장에서는 있다. */
	class UPDStationViewModel* FindStationViewModel() const;
	/** 레이드 맵인지다. 레이드 나가기는 네트워크 코어가 탈출·손실 결과를 확정하고 개인 거점으로 보낸다. */
	bool IsInRaid() const;
	/** 로컬 플레이어가 지금 레이드에서 나가기를 요청할 수 있는지다. 이미 나가는 중이거나 레이드가 끝나는 중이면 거짓이다. 최종 판정은 서버가 한다. */
	bool CanLeaveRaid() const;
	void PresentRaidResult(bool bExtracted, bool bPartyResolved);
	void StartRaidSpectating();
	void HoldRaidSpectatorView();
	bool CanSwitchRaidSpectatorTarget() const;
	void SetRaidCinematicActive(bool bActive);
	bool IsRaidCinematicActive() const { return PreRaidCinematicVisibility.IsSet(); }
	void AcknowledgeRaidResult();
	bool PresentStationRaidResult(bool bExtracted);
	void DismissRaidResult();
	/** 최종 보스 엔딩 화면을 레이드 종료 화면·메뉴를 모두 닫은 뒤 가장 위(Modal)에 띄운다. 레이아웃이 없으면 null이다. */
	class UPDEndingWidget* PresentRaidEnding();
	/** 지금 떠 있는 엔딩 화면이다. UI 입력 전처리기가 엔딩 중 입력(ESC 포함)을 건너뛰기로 보낼 때 쓴다. */
	class UPDEndingWidget* GetActiveRaidEnding() const { return ActiveRaidEnding.Get(); }
	/** 정거장·레이드에서는 나가기만 된다(정거장 방장은 종료 투표 시작). 게임 종료는 먼저 나간 뒤에 한다. */
	bool CanRequestGameExit(bool bQuitApplication = false) const;
	bool RequestGameExit(bool bQuitApplication);
	bool UsesPrototypeExit() const { return !OnGameExitRequested.IsBound() && !IsInStation() && !IsInRaid(); }
	/** 공용 확인창을 Modal 레이어에 띄운다. 확인창 클래스가 없으면 띄우지 않고 null을 돌려준다. */
	UPDConfirmDialogWidget* ShowConfirmDialog(FPDConfirmDialogArgs Args);

	/** Network integration owns save completion, session cleanup and final travel/quit. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|UI")
	FPDGameExitRequested OnGameExitRequested;

	/** OnGameExitRequested를 처리하던 쪽이 나가기에 실패하면 호출한다. 열려 있는 메뉴가 다시 조작 가능해진다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	void NotifyGameExitFailed(const FString& Error) { OnGameExitFailed.Broadcast(Error); }

	UPROPERTY(BlueprintAssignable, Category = "PADO|UI")
	FPDGameExitFailed OnGameExitFailed;

	/** 정거장 방장의 나가기 요청이 종료 투표로 시작됐다. 기다리던 Esc 메뉴는 닫고 투표 창이 결과를 보인다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	void NotifyStationExitVoteStarted() { OnStationExitVoteStarted.Broadcast(); }

	UPROPERTY(BlueprintAssignable, Category = "PADO|UI")
	FPDStationExitVoteStarted OnStationExitVoteStarted;

	UFUNCTION(BlueprintPure, Category = "PADO|UI")
	UPDPrimaryLayoutWidget* GetPrimaryLayout() const { return PrimaryLayout; }

	/** Returns this player's viewmodel of the class, creating it on the first request. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI", meta = (DeterminesOutputType = "ViewModelClass"))
	UPDViewModelBase* FindOrCreateViewModel(TSubclassOf<UPDViewModelBase> ViewModelClass);

	template <typename ViewModelT>
	ViewModelT* FindOrCreateViewModel()
	{
		return Cast<ViewModelT>(FindOrCreateViewModel(ViewModelT::StaticClass()));
	}

private:
	/** 탄종 키를 누른 시각(FPlatformTime 초)이다. 누르고 있지 않으면 음수다. */
	double AmmoKeyPressedAt = -1.0;
	/** 이번 누르기에서 길게 누르기로 목록을 이미 열었는지다. */
	bool bAmmoKeyHoldOpened = false;
	enum class ERaidEndStage : uint8 { None, Moment, Outcome, Spectating, Waiting, Debrief };
	void ResetRaidEndPresentation();
	void SetRaidEndStage(ERaidEndStage Stage);
	void ShowRaidEndScreen(EPDRaidEndScreen Screen);
	void HoldRaidEndCamera();
	void ReleaseRaidEndCamera();
	UFUNCTION()
	void RefreshRaidEndPresentation();
	TWeakObjectPtr<APDRaidGameState> RaidEndState;
	TWeakObjectPtr<UPDRaidEndWidget> RaidEndScreen;
	TWeakObjectPtr<class UPDRaidDeathCameraModifier> RaidEndCamera;
	FTimerHandle RaidEndSceneTimer;
	ERaidEndStage RaidEndStage = ERaidEndStage::None;
	bool bRaidEndExtracted = false;
	bool bRaidEndFinisher = false;

	bool PushRaidResult(TFunctionRef<void(UPDRaidResultWidget&)> Setup);
	friend class FPDStationDoorUITest;
	void CreatePrimaryLayout(APlayerController* PlayerController);
	void DestroyPrimaryLayout();
	void AddUIInputMapping();
	void RemoveUIInputMapping();
	void RestoreGameplayInput();

	/** 맵 로딩 뒤 레이아웃이 화면에서 빠졌으면 다시 만들고, 뷰모델이 새 맵에 다시 연결하게 한다. Seamless Travel 대응. */
	void HandlePostLoadMap(UWorld* LoadedWorld);
	/** 월드의 GameState 종류에 맞는 화면(정거장 HUD, 레이드 로딩)을 띄운다. GameState 복제를 잠시 기다린다. */
	void OpenWorldScreens();
	void BindStationPrepInput(APlayerController* PlayerController);
	void UnbindStationPrepInput();
	void HandleStationPrepAction();
	/** 통합 나가기(Flow.RequestLeaveSession)로 레이드 나가기를 보내고 서버 결과(LeaveRaid)를 기다린다. */
	bool RequestLeaveRaid();
	UFUNCTION()
	void HandleRaidLeaveResult(FName Request, bool bSuccess, const FString& Reason);
	UFUNCTION()
	void HandleRaidLeaveFlowFailure(const FPDSessionOperationResult& Result);
	void ResetRaidLeaveRequest();
	TWeakObjectPtr<APDPlayerController> RaidLeaveController;
	TWeakObjectPtr<UPDGameFlowSubsystem> RaidLeaveFlow;
	/** 레이드 나가기를 보냈고 아직 이동하지 않았다. 같은 요청을 다시 보내지 않게 한다. */
	bool bRaidLeavePending = false;
	TWeakObjectPtr<UPDRaidResultWidget> RaidResultWidget;
	TWeakObjectPtr<class UPDEndingWidget> ActiveRaidEnding;
	TOptional<ESlateVisibility> PreRaidCinematicVisibility;

	FDelegateHandle PostLoadMapHandle;
	FTimerHandle WorldScreenTimer;
	int32 WorldScreenAttempts = 0;
	TWeakObjectPtr<class UEnhancedInputComponent> StationPrepInputComponent;
	uint32 StationPrepBindingHandle = 0;

	UPROPERTY(Transient)
	TObjectPtr<UPDPrimaryLayoutWidget> PrimaryLayout;

	/** 게임 화면 오른쪽 위 저장 상태 표시다. 메뉴·확인창 위에 그린다. */
	UPROPERTY(Transient)
	TObjectPtr<class UPDSaveStatusWidget> SaveStatusWidget;

	/** 서버가 이 플레이어의 NPC 이용을 시작·종료하면 서비스 창을 열고 닫는다. 명령 컴포넌트는 컨트롤러에 있다. */
	void BindServiceCommands(APlayerController* PlayerController);
	void UnbindServiceCommands();
	void HandleOpenedServiceChanged();
	/** 플레이어가 Esc·닫기로 창을 닫았으면 서버의 NPC 이용도 끝낸다. */
	void HandleServiceScreenDeactivated(TWeakObjectPtr<class UPDNPCTradeWidget> Screen, TWeakObjectPtr<const class APDServiceNPC> ExpectedNPC);
	TWeakObjectPtr<class UPDInventoryCommandComponent> ServiceCommands;
	FDelegateHandle ServiceChangedHandle;
	TWeakObjectPtr<class UPDNPCTradeWidget> ServiceScreen;
	FDelegateHandle ServiceScreenDeactivatedHandle;
	TWeakObjectPtr<const AActor> ServiceScreenNPC;
	TWeakObjectPtr<const class APDServiceNPC> StationReturnNPC;
	FPDNPCMenuBookmark StationReturnBookmark;
	bool bStationServiceReturnPending = false;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> UIInputMapping;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPDViewModelBase>> ViewModels;

	TSharedPtr<IInputProcessor> GameMenuInputProcessor;
};
