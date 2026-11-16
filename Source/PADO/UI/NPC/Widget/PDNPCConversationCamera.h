#pragma once

#include "UObject/WeakObjectPtrTemplates.h"

class AActor;
class ACameraActor;
class APlayerController;
class APDServiceNPC;
class UPDNPCTradeWidget;

/** The local view target belongs to the NPC conversation session. */
class FPDNPCConversationCamera
{
public:
	void Start(const UPDNPCTradeWidget& Screen, const APDServiceNPC& NPC);
	void Stop(bool bRestoreView = true);

private:
	TWeakObjectPtr<ACameraActor> ConversationCamera;
	TWeakObjectPtr<AActor> PreviousViewTarget;
	TWeakObjectPtr<APlayerController> CameraController;
	bool bMenuPresentationCamera = false;
};
