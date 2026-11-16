#include "UI/NPC/Widget/PDNPCConversationCamera.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "NPC/PDServiceNPC.h"
#include "UI/NPC/Widget/PDNPCTradeWidget.h"

void FPDNPCConversationCamera::Start(const UPDNPCTradeWidget& Screen, const APDServiceNPC& NPC)
{
	const auto ReturnTarget = PreviousViewTarget;
	const bool bRetarget = ConversationCamera.IsValid();
	Stop(!bRetarget);
	APlayerController* Controller = Screen.GetOwningPlayer();
	UWorld* World = Screen.GetWorld();
	const USceneComponent* Anchor = NPC.GetConversationCameraAnchor();
	if (!Screen.IsActivated() || !Anchor || !Controller || !Controller->IsLocalController() || !Controller->GetPawn() || !Controller->PlayerCameraManager || !World) return;
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACameraActor* Camera = World->SpawnActor<ACameraActor>(Anchor->GetComponentLocation(), Anchor->GetComponentRotation(), Params);
	if (!Camera) return;
	if (NPC.ActorHasTag(TEXT("PD.Station.MenuService")))
	{
		Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
		const FName CameraTag(*FString::Printf(TEXT("PD.Station.Camera.%s"), *NPC.GetDataHandle().RowName.ToString()));
		const ACameraActor* AuthoredCamera = nullptr;
		for (TActorIterator<ACameraActor> It(World); It; ++It)
			if (It->ActorHasTag(CameraTag)) { AuthoredCamera = *It; break; }
		// Keep the existing supplier map compatible without sending other NPCs to Maru.
		if (!AuthoredCamera && NPC.GetDataHandle().RowName == TEXT("NPC_Supplier"))
			for (TActorIterator<ACameraActor> It(World); It; ++It)
				if (It->ActorHasTag(TEXT("PD.Station.SupplierCamera"))) { AuthoredCamera = *It; break; }
		if (AuthoredCamera)
		{
			Camera->SetActorTransform(AuthoredCamera->GetActorTransform());
			Camera->GetCameraComponent()->SetFieldOfView(AuthoredCamera->GetCameraComponent()->FieldOfView);
			Camera->GetCameraComponent()->bOverrideAspectRatioAxisConstraint = AuthoredCamera->GetCameraComponent()->bOverrideAspectRatioAxisConstraint;
			Camera->GetCameraComponent()->AspectRatioAxisConstraint = AuthoredCamera->GetCameraComponent()->AspectRatioAxisConstraint;
		}
	}
	PreviousViewTarget = bRetarget && ReturnTarget.IsValid() ? ReturnTarget.Get() : Controller->GetViewTarget();
	// Return to the actual entry view. Home shortcuts and the trader directory
	// have different HUD selections, so forcing the directory camera desynchronizes them.
	CameraController = Controller;
	ConversationCamera = Camera;
	bMenuPresentationCamera = NPC.ActorHasTag(TEXT("PD.Station.MenuService"));
	if (bMenuPresentationCamera)
	{
		Controller->SetViewTarget(Camera);
		Controller->PlayerCameraManager->StartCameraFade(bRetarget ? .3f : 1.f, 0.f, .16f, FLinearColor::Black, false, false);
	}
	else Controller->SetViewTargetWithBlend(Camera, .45f, VTBlend_EaseInOut, 2.f);
}

void FPDNPCConversationCamera::Stop(const bool bRestoreView)
{
	ACameraActor* Camera = ConversationCamera.Get();
	APlayerController* Controller = CameraController.Get();
	if (bRestoreView && Camera && Controller && Controller->GetViewTarget() == Camera)
	{
		AActor* Restore = PreviousViewTarget.Get();
		if (bMenuPresentationCamera)
		{
			Controller->SetViewTarget(Restore ? Restore : Controller->GetPawn());
			if (Controller->PlayerCameraManager)
				Controller->PlayerCameraManager->StartCameraFade(1.f, 0.f, .22f, FLinearColor::Black, false, false);
		}
		else Controller->SetViewTargetWithBlend(Restore ? Restore : Controller->GetPawn(), .35f, VTBlend_EaseInOut, 2.f);
	}
	// 복귀 보간 중에는 이전 카메라의 시점이 필요하다. 닫는 순간 시작된 보간도 동일하게 처리한다.
	if (Camera) Camera->SetLifeSpan(.5f);
	ConversationCamera.Reset();
	PreviousViewTarget.Reset();
	CameraController.Reset();
	bMenuPresentationCamera = false;
}
