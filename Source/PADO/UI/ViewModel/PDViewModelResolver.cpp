#include "UI/ViewModel/PDViewModelResolver.h"

#include "Blueprint/UserWidget.h"
#include "Engine/LocalPlayer.h"
#include "UI/PDUISubsystem.h"
#include "UI/ViewModel/PDViewModelBase.h"

UObject* UPDViewModelResolver::CreateInstance(const UClass* ExpectedType, const UUserWidget* UserWidget, const UMVVMView* View) const
{
	// Design-time previews have no local player, so nothing is resolved there.
	const ULocalPlayer* LocalPlayer = UserWidget ? UserWidget->GetOwningLocalPlayer() : nullptr;
	UPDUISubsystem* UISubsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	if (!UISubsystem)
	{
		return nullptr;
	}

	return UISubsystem->FindOrCreateViewModel(const_cast<UClass*>(ExpectedType));
}

#if WITH_EDITOR
bool UPDViewModelResolver::DoesSupportViewModelClass(const UClass* Class) const
{
	return Class && Class->IsChildOf<UPDViewModelBase>() && Super::DoesSupportViewModelClass(Class);
}
#endif
