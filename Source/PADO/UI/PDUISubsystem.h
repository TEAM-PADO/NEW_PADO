#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "UI/Enum/PDUILayer.h"
#include "PDUISubsystem.generated.h"

class APlayerController;
class UCommonActivatableWidget;
class UInputMappingContext;
class UPDPrimaryLayoutWidget;
class UPDViewModelBase;
class IInputProcessor;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameExitRequested, bool, bQuitApplication);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPDGameExitFailed, const FString&, Error);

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

	bool IsGameplayWorld() const;
	/** GameMenu·Menu·Modal 레이어에 열린 창이 있는지다. 새 창을 열거나 월드 안내를 숨길 때 쓴다. HUD는 창으로 보지 않는다. */
	bool IsWindowOpen() const;
	/** HUD 목록은 게임 입력을 유지한다. Esc는 목록 하나를 닫고 같은 입력으로 메뉴를 열지 않는다. */
	bool HandleRaidHUDKey(FKey Key);
	bool HandleRaidHUDWheel(float Delta);
	void CancelRaidHUDLists();
	/** 정거장 맵인지다. 정거장 나가기는 네트워크 코어의 저장·개인 거점 복귀 흐름(RequestLeaveStation)을 쓴다. */
	bool IsInStation() const;
	/** 정거장에서는 나가기만 된다(방장은 전원 교환 완료 후). 게임 종료는 정거장을 먼저 나간 뒤에 한다. */
	bool CanRequestGameExit(bool bQuitApplication = false) const;
	bool RequestGameExit(bool bQuitApplication);
	bool UsesPrototypeExit() const { return !OnGameExitRequested.IsBound() && !IsInStation(); }

	/** Network integration owns save completion, session cleanup and final travel/quit. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|UI")
	FPDGameExitRequested OnGameExitRequested;

	/** OnGameExitRequested를 처리하던 쪽이 나가기에 실패하면 호출한다. 열려 있는 메뉴가 다시 조작 가능해진다. */
	UFUNCTION(BlueprintCallable, Category = "PADO|UI")
	void NotifyGameExitFailed(const FString& Error) { OnGameExitFailed.Broadcast(Error); }

	UPROPERTY(BlueprintAssignable, Category = "PADO|UI")
	FPDGameExitFailed OnGameExitFailed;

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
	/** 이미 만든 정거장 뷰모델이다. 정거장 HUD가 만들므로 정거장에서는 있다. */
	class UPDStationViewModel* FindStationViewModel() const;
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

	FDelegateHandle PostLoadMapHandle;
	FTimerHandle WorldScreenTimer;
	int32 WorldScreenAttempts = 0;
	TWeakObjectPtr<class UEnhancedInputComponent> StationPrepInputComponent;
	uint32 StationPrepBindingHandle = 0;

	UPROPERTY(Transient)
	TObjectPtr<UPDPrimaryLayoutWidget> PrimaryLayout;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> UIInputMapping;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPDViewModelBase>> ViewModels;

	TSharedPtr<IInputProcessor> GameMenuInputProcessor;
};
