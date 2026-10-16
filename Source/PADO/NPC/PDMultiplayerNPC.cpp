// Copyright PADO. All Rights Reserved.

#include "NPC/PDMultiplayerNPC.h"

#include "Character/PDCharacterBase.h"
#include "CommonActivatableWidget.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "NPC/PDNPCPromptComponent.h"
#include "UI/FrontEnd/PDMultiplayerWidget.h"
#include "UI/PDUILog.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"

APDMultiplayerNPC::APDMultiplayerNPC()
{
	Prompt->NameKey = TEXT("NPC.Departure.Name");
}

bool APDMultiplayerNPC::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	return Context.Instigator != nullptr;
}

bool APDMultiplayerNPC::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	APlayerController* PlayerController = Context.Instigator ? Cast<APlayerController>(Context.Instigator->GetController()) : nullptr;
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		// 서버에서 원격 클라이언트의 화면은 열 수 없다. 거점은 혼자 쓰므로 이 경우는 무시한다.
		UE_LOG(LogPDUI, Log, TEXT("%s: multiplayer screen opens only for the local player."), *GetName());
		return false;
	}

	ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer();
	UPDUISubsystem* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	// 다른 창이 열려 있으면 그 창을 먼저 닫게 둔다. 같은 창이 겹쳐 열리지 않는다.
	if (!UI || !UI->GetPrimaryLayout() || UI->IsWindowOpen())
	{
		return false;
	}
	TSubclassOf<UCommonActivatableWidget> Class = ScreenClass.LoadSynchronous();
	if (!Class)
	{
		Class = GetDefault<UPDUISettings>()->MultiplayerClass.LoadSynchronous();
	}
	if (!Class)
	{
		Class = UPDMultiplayerWidget::StaticClass();
	}
	return UI->PushWidgetToLayer(EPDUILayer::Menu, Class) != nullptr;
}
