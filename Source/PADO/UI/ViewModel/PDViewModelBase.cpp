#include "UI/ViewModel/PDViewModelBase.h"

#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"

void UPDViewModelBase::InitializeViewModel(ULocalPlayer* InOwningLocalPlayer)
{
	OwningLocalPlayer = InOwningLocalPlayer;
	OnViewModelInitialized();
}

void UPDViewModelBase::DeinitializeViewModel()
{
	OnViewModelDeinitialized();
	OwningLocalPlayer.Reset();
}

void UPDViewModelBase::HandlePlayerControllerChanged(APlayerController* NewPlayerController)
{
	OnPlayerControllerChanged(NewPlayerController);
}

void UPDViewModelBase::HandleWorldChanged()
{
	OnWorldChanged();
}

APlayerController* UPDViewModelBase::GetOwningPlayerController() const
{
	const ULocalPlayer* LocalPlayer = OwningLocalPlayer.Get();
	return LocalPlayer ? LocalPlayer->GetPlayerController(LocalPlayer->GetWorld()) : nullptr;
}
