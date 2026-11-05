#include "UI/NPC/Widget/PDNPCConversationCamera.h"

#include "Camera/CameraActor.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "NPC/PDServiceNPC.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"

void FPDNPCConversationCamera::Start(const UPDNPCTradeWidget& Screen, const APDServiceNPC& NPC)
{
	Stop();
	APlayerController* Controller = Screen.GetOwningPlayer();
	UWorld* World = Screen.GetWorld();
	const USceneComponent* Anchor = NPC.GetConversationCameraAnchor();
	if (!Screen.IsActivated() || !Anchor || !Controller || !Controller->IsLocalController() || !Controller->GetPawn() || !Controller->PlayerCameraManager || !World) return;
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACameraActor* Camera = World->SpawnActor<ACameraActor>(Anchor->GetComponentLocation(), Anchor->GetComponentRotation(), Params);
	if (!Camera) return;
	PreviousViewTarget = Controller->GetViewTarget();
	CameraController = Controller;
	ConversationCamera = Camera;
	Controller->SetViewTargetWithBlend(Camera, .45f, VTBlend_EaseInOut, 2.f);
}

void FPDNPCConversationCamera::Stop()
{
	ACameraActor* Camera = ConversationCamera.Get();
	APlayerController* Controller = CameraController.Get();
	if (Camera && Controller && Controller->GetViewTarget() == Camera)
	{
		AActor* Restore = PreviousViewTarget.Get();
		Controller->SetViewTargetWithBlend(Restore ? Restore : Controller->GetPawn(), .35f, VTBlend_EaseInOut, 2.f);
	}
	// 복귀 보간 중에는 이전 카메라의 시점이 필요하다. 닫는 순간 시작된 보간도 동일하게 처리한다.
	if (Camera) Camera->SetLifeSpan(.5f);
	ConversationCamera.Reset();
	PreviousViewTarget.Reset();
	CameraController.Reset();
}
