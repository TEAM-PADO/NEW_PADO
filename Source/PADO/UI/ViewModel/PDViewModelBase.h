#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "PDViewModelBase.generated.h"

class APlayerController;
class ULocalPlayer;

/**
 * Base class for PADO viewmodels. One instance per local player, created and owned by UPDUISubsystem.
 * Client-local and never replicated: mirror other systems' replicated state and forward requests;
 * never decide game results here.
 */
UCLASS(Blueprintable)
class PADO_API UPDViewModelBase : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** Called by UPDUISubsystem right after creation. */
	void InitializeViewModel(ULocalPlayer* InOwningLocalPlayer);

	/** Called by UPDUISubsystem before the local player goes away. */
	void DeinitializeViewModel();

	/** Called by UPDUISubsystem when the local player's controller changes, e.g. after travel. */
	void HandlePlayerControllerChanged(APlayerController* NewPlayerController);

	/** Called by UPDUISubsystem after a map finishes loading, including seamless travel that keeps the controller. */
	void HandleWorldChanged();

	UFUNCTION(BlueprintPure, Category = "PADO|UI")
	ULocalPlayer* GetOwningLocalPlayer() const { return OwningLocalPlayer.Get(); }

	UFUNCTION(BlueprintPure, Category = "PADO|UI")
	APlayerController* GetOwningPlayerController() const;

protected:
	/** Start listening to game state here. */
	virtual void OnViewModelInitialized() {}

	/** Stop listening to game state here. */
	virtual void OnViewModelDeinitialized() {}

	/** Rebind to the new controller's pawn and state here; NewPlayerController can be null. */
	virtual void OnPlayerControllerChanged(APlayerController* NewPlayerController) {}

	/** Rebind to the new world's game state here. The controller may be the same object as before. */
	virtual void OnWorldChanged() {}

private:
	TWeakObjectPtr<ULocalPlayer> OwningLocalPlayer;
};
