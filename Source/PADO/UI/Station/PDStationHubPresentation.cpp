#include "UI/Station/PDStationHUDWidget.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanelSlot.h"
#include "Character/PDPlayerController.h"
#include "CommonTextBlock.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "InputCoreTypes.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/PDUISubsystem.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"

ACameraActor* UPDStationHUDWidget::FindMenuCamera(const UObject* Context)
{
	UWorld* World = GEngine && Context ? GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World) return nullptr;
	for (TActorIterator<ACameraActor> It(World); It; ++It)
		if (It->ActorHasTag(TEXT("PD.Station.HubCamera"))) return *It;
	return nullptr;
}

TOptional<FUIInputConfig> UPDStationHUDWidget::GetDesiredInputConfig() const
{
	if (!FindMenuCamera(this)) return Super::GetDesiredInputConfig();
	FUIInputConfig Config(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
	Config.bIgnoreMoveInput = true;
	Config.bIgnoreLookInput = true;
	return Config;
}

void UPDStationHUDWidget::InitializeMenuHub()
{
	MenuCamera = FindMenuCamera(this);
	if (!MenuCamera.IsValid()) return;
	if (auto* Controller = GetOwningPlayer(); Controller && Controller->IsLocalController())
	{
		MenuCameraController = Controller;
		bPreviousAutoManageCamera = Controller->bAutoManageActiveCameraTarget;
		Controller->bAutoManageActiveCameraTarget = false;
	}
	SetIsFocusable(true);
	// The authored background must receive clicks even outside the buttons.
	if (UWidget* Root = GetRootWidget()) Root->SetVisibility(ESlateVisibility::Visible);
	const auto Bind = [this](const TCHAR* Name, TFunction<void()> Action)
	{
		if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, Name))
			Button->OnClicked().AddWeakLambda(this, [Action = MoveTemp(Action)] { Action(); });
	};
	Bind(TEXT("HubSupplierButton"), [this]
	{
		if (auto* Controller = GetOwningPlayer())
			if (auto* Commands = Controller->FindComponentByClass<UPDInventoryCommandComponent>())
			Commands->RequestOpenStationService(TEXT("NPC_Supplier"));
	});
	Bind(TEXT("HubBlacksmithButton"), [this]
	{
		if (auto* Controller = GetOwningPlayer())
			if (auto* Commands = Controller->FindComponentByClass<UPDInventoryCommandComponent>())
				Commands->RequestOpenStationService(TEXT("NPC_Blacksmith"));
	});
	Bind(TEXT("HubCoreSpecialistButton"), [this]
	{
		if (auto* Controller = GetOwningPlayer())
			if (auto* Commands = Controller->FindComponentByClass<UPDInventoryCommandComponent>())
				Commands->RequestOpenStationService(TEXT("NPC_CoreSpecialist"));
	});
	Bind(TEXT("HubTradersButton"), [this] { ShowTraderDirectory(true); });
	Bind(TEXT("HubHomeButton"), [this] { ShowTraderDirectory(false); });
	Bind(TEXT("HubDirectoryBack"), [this] { ShowTraderDirectory(false); });
	Bind(TEXT("HubDepartureButton"), [this]
	{
		if (ViewModel && ViewModel->IsLocalReady()) { ViewModel->RequestToggleReady(); return; }
		if (auto* Player = GetOwningLocalPlayer())
			if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->OpenStationPreparation();
	});
	Bind(TEXT("HubInventoryButton"), [this]
	{
		if (auto* Controller = Cast<APDPlayerController>(GetOwningPlayer())) Controller->RequestToggleInventory();
	});
	if (auto* Controller = GetOwningPlayer())
	{
		MenuServices = Controller->FindComponentByClass<UPDServiceComponent>();
		if (auto* Service = MenuServices.Get()) MenuServiceChangedHandle = Service->OnRuntimeChanged.AddUObject(this, &ThisClass::Refresh);
	}
	EstablishMenuCamera();
	TraderEntrances.SetNum(4);
	const TCHAR* Roles[] = {TEXT("Supplier"), TEXT("Blacksmith"), TEXT("CoreSpecialist"), TEXT("Vacant")};
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		for (int32 Index = 0; Index < 4; ++Index)
			if (It->ActorHasTag(FName(*FString::Printf(TEXT("PD.Station.Entrance.%s"), Roles[Index])))) TraderEntrances[Index] = *It;
	ShowTraderDirectory(false);
}

void UPDStationHUDWidget::UpdateTraderMarkers(const FGeometry& Geometry)
{
	if (!bTraderDirectoryOpen) return;
	for (int32 Index = 0; Index < TraderEntrances.Num(); ++Index)
	{
		const auto* Entrance = TraderEntrances[Index].Get();
		FVector2D Point;
		if (!Entrance || !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(GetOwningPlayer(), Entrance->GetActorLocation(), Point, true)) continue;
		const auto Find = [this, Index](const TCHAR* Prefix) { return GetWidgetFromName(FName(*FString::Printf(TEXT("%s%d"), Prefix, Index))); };
		if (auto* Dot = Find(TEXT("TraderDot")))
			if (auto* DotSlot = Cast<UCanvasPanelSlot>(Dot->Slot)) DotSlot->SetPosition(Point);
		auto* Card = Find(TEXT("TraderCard"));
		auto* Line = Find(TEXT("TraderLine"));
		if (!Card || !Line) continue;
		const auto& CardGeometry = Card->GetCachedGeometry();
		const FVector2D End = Geometry.AbsoluteToLocal(CardGeometry.LocalToAbsolute(CardGeometry.GetLocalSize() * FVector2D(.5f, 1.f)));
		const FVector2D Delta = End - Point;
		if (auto* LineSlot = Cast<UCanvasPanelSlot>(Line->Slot))
		{
			LineSlot->SetPosition((Point + End) * .5f);
			LineSlot->SetSize(FVector2D(Delta.Size(), LineSlot->GetSize().Y));
			Line->SetRenderTransformAngle(FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X)));
		}
	}
}

void UPDStationHUDWidget::ShowTraderDirectory(const bool bShow)
{
	if (!MenuCamera.IsValid()) return;
	ACameraActor* Target = GetHomePresentationCamera();
	if (bShow)
	{
		for (TActorIterator<ACameraActor> It(GetWorld()); It; ++It)
			if (It->ActorHasTag(TEXT("PD.Station.TradersCamera"))) { Target = *It; break; }
	}
	bTraderDirectoryOpen = bShow;
	for (const auto& Entry : { TPair<const TCHAR*, bool>(TEXT("HubHomeButton"), !bShow), TPair<const TCHAR*, bool>(TEXT("HubTradersButton"), bShow) })
		if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, Entry.Key))
		{
			Button->SetIsSelectable(true);
			Button->SetIsSelected(Entry.Value, false);
		}
	for (const auto& Entry : {TPair<const TCHAR*, bool>(TEXT("HubHomeSurface"), !bShow),
		TPair<const TCHAR*, bool>(TEXT("HubDirectorySurface"), bShow)})
		if (auto* Surface = PDUIAuthored::Find<UWidget>(*this, Entry.Key))
			Surface->SetVisibility(Entry.Value ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (auto* Controller = GetOwningPlayer(); Controller && Controller->PlayerCameraManager && Controller->GetPawn())
	{
		// Distant menu sets cut under a short fade; they never fly through the level.
		Controller->SetViewTarget(Target);
		Controller->PlayerCameraManager->StartCameraFade(1.f, 0.f, .22f, FLinearColor::Black, false, false);
		bMenuCameraEstablished = true;
	}
}

bool UPDStationHUDWidget::NativeOnHandleBackAction()
{
	if (bTraderDirectoryOpen) { ShowTraderDirectory(false); return true; }
	if (MenuCamera.IsValid())
	{
		if (auto* Player = GetOwningLocalPlayer())
			if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->OpenGameMenu();
		return true;
	}
	return Super::NativeOnHandleBackAction();
}

ACameraActor* UPDStationHUDWidget::GetHomePresentationCamera()
{
	// All party members share the authored four-person frame, including clients
	// spawning at a different PlayerStart. Never offset the composition per pawn.
	return MenuCamera.Get();
}

void UPDStationHUDWidget::EstablishMenuCamera()
{
	if (!MenuCamera.IsValid()) return;
	auto* Controller = GetOwningPlayer();
	if (!Controller || !Controller->IsLocalController() || !Controller->GetPawn() || !Controller->PlayerCameraManager) return;
	if (bMenuCameraEstablished)
	{
		// Remote possession can deliver ClientSetViewTarget after the HUD opens.
		// Only recover a pawn target; NPC and other authored cameras keep ownership.
		if (Controller->GetViewTarget() == Controller->GetPawn()) ShowTraderDirectory(bTraderDirectoryOpen);
		return;
	}
	Controller->SetViewTargetWithBlend(GetHomePresentationCamera(), .35f, VTBlend_EaseInOut, 2.f);
	bMenuCameraEstablished = true;
}

void UPDStationHUDWidget::RefreshMenuHub()
{
	if (!MenuCamera.IsValid() || !ViewModel) return;
	if (auto* Credits = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("HubCreditsText")))
		Credits->SetText(MenuServices.IsValid()
			? FText::AsNumber(MenuServices->GetRuntimeState().Money) : FText::FromString(TEXT("—")));
	const bool bAvailable = ViewModel->IsInStation() && !ViewModel->IsLocalLeaving()
		&& ViewModel->GetPhase() == EPDStationPhase::StationOpen;
	if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("HubSupplierButton"))) Button->SetIsEnabled(bAvailable);
	if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("HubBlacksmithButton"))) Button->SetIsEnabled(bAvailable);
	// Keep the doctor's entry staged until a single service and its authored shot exist.
	int32 CoreServices = 0, CoreCameras = 0;
	for (TActorIterator<APDServiceNPC> It(GetWorld()); It; ++It)
		if (It->ActorHasTag(TEXT("PD.Station.MenuService")) && It->GetDataHandle().RowName == TEXT("NPC_CoreSpecialist")) ++CoreServices;
	for (TActorIterator<ACameraActor> It(GetWorld()); It; ++It)
		if (It->ActorHasTag(TEXT("PD.Station.Camera.NPC_CoreSpecialist"))) ++CoreCameras;
	const bool bCoreAuthored = CoreServices == 1 && CoreCameras == 1;
	if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("HubCoreSpecialistButton"))) Button->SetIsEnabled(bAvailable && bCoreAuthored);
	if (auto* Status = PDUIAuthored::Find<UWidget>(*this, TEXT("TraderStatus2")))
		Status->SetVisibility(bCoreAuthored ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	for (const TCHAR* Name : {TEXT("TraderDot2"), TEXT("TraderLine2")})
		if (auto* Marker = PDUIAuthored::Find<UWidget>(*this, Name))
			Marker->SetVisibility(bCoreAuthored ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("HubDepartureButton")))
	{
		Button->SetIsEnabled(bAvailable && ViewModel->CanToggleReady() && !ViewModel->IsExitVoteActive());
		Button->SetButtonText(ViewModel->IsLocalReady() ? INVTEXT("준비 취소") : INVTEXT("플레이"));
	}
	if (ReadyHintText) ReadyHintText->SetVisibility(ESlateVisibility::Collapsed);
}

void UPDStationHUDWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (MenuCamera.IsValid()) SetVisibility(ESlateVisibility::Visible);
}

UWidget* UPDStationHUDWidget::NativeGetDesiredFocusTarget() const
{
	return MenuCamera.IsValid() ? const_cast<UPDStationHUDWidget*>(this) : Super::NativeGetDesiredFocusTarget();
}

FReply UPDStationHUDWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FKey Button = Event.GetEffectingButton();
	if (IsActivated() && MenuCamera.IsValid() && (Button == EKeys::LeftMouseButton || Button == EKeys::RightMouseButton))
	{
		// Child buttons handle their own clicks first. Empty space keeps focus in the hub.
		return FReply::Handled().SetUserFocus(TakeWidget(), EFocusCause::Mouse);
	}
	return Super::NativeOnMouseButtonDown(Geometry, Event);
}

FReply UPDStationHUDWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (IsActivated() && MenuCamera.IsValid() && Event.GetKey() == EKeys::Tab)
	{
		if (!Event.IsRepeat())
			if (auto* Controller = Cast<APDPlayerController>(GetOwningPlayer())) Controller->RequestToggleInventory();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
