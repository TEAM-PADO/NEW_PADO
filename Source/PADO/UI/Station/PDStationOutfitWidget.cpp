#include "UI/Station/PDStationOutfitWidget.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/PDClothingMaterialComponent.h"
#include "Character/PDPlayerController.h"
#include "Character/PDPlayerState.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/WrapBox.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "TPSCharacterBase.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/PDPrimaryLayoutWidget.h"
#include "UI/PDUISubsystem.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

namespace
{
	const FName OutfitRequest(TEXT("Clothing"));
	const FName MaskPart(TEXT("Mask"));
	const FName BeigeSwatch(TEXT("Beige"));
}

UPDStationOutfitWidget::UPDStationOutfitWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bIsBackHandler = true;
}

UPDClothingMaterialComponent* UPDStationOutfitWidget::GetClothing() const
{
	const auto* Character = Cast<ATPSCharacterBase>(GetOwningPlayerPawn());
	return Character ? Character->GetClothingMaterialComponent() : nullptr;
}

void UPDStationOutfitWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (auto* Close = Cast<UButton>(GetWidgetFromName(TEXT("CloseButton"))))
		Close->OnClicked.AddDynamic(this, &ThisClass::DeactivateWidget);
	if (auto* Save = Cast<UPDButtonBase>(GetWidgetFromName(TEXT("SaveButton"))))
	{
		Save->OnClicked().AddWeakLambda(this, [this]
		{
			auto* Controller = Cast<APDPlayerController>(GetOwningPlayer());
			if (!Controller || bSaving) return;
			bSaving = true;
			if (auto* Status = Cast<UTextBlock>(GetWidgetFromName(TEXT("SaveStatus"))))
				Status->SetText(NSLOCTEXT("PADO.StationOutfit", "Saving", "저장 중…"));
			RefreshSelection();
			Controller->RequestStationClothing(Selection);
		});
	}
}

void UPDStationOutfitWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	bSaving = false;
	bSaveConfirmed = false;
	Selection = {};
	if (auto* Controller = Cast<APDPlayerController>(GetOwningPlayer()))
	{
		if (const auto* State = Controller->GetPlayerState<APDPlayerState>())
			if (const auto* Clothing = GetClothing()) Selection = Clothing->ResolveSelection(State->GetClothingSelection());
		Controller->OnStationRequestResult.AddUniqueDynamic(this, &ThisClass::HandleSaveResult);
	}
	if (auto* Status = Cast<UTextBlock>(GetWidgetFromName(TEXT("SaveStatus")))) Status->SetText(FText::GetEmpty());
	BuildSwatches();
	RefreshSelection();
	const auto* Player = GetOwningLocalPlayer();
	const auto* UI = Player ? Player->GetSubsystem<UPDUISubsystem>() : nullptr;
	const auto* Layout = UI ? UI->GetPrimaryLayout() : nullptr;
	const auto* HUDStack = Layout ? Layout->GetLayerStack(EPDUILayer::HUD) : nullptr;
	if (auto* HUD = HUDStack ? HUDStack->GetActiveWidget() : nullptr)
	{
		HomeHUD = HUD;
		HomeHUDVisibility = HUD->GetVisibility();
		HUD->SetVisibility(ESlateVisibility::Hidden);
	}
	StartPreviewCamera();
}

void UPDStationOutfitWidget::NativeOnDeactivated()
{
	StopPreview();
	if (auto* Controller = Cast<APDPlayerController>(GetOwningPlayer()))
	{
		Controller->OnStationRequestResult.RemoveDynamic(this, &ThisClass::HandleSaveResult);
		if (!bSaveConfirmed)
		{
			if (const auto* State = Controller->GetPlayerState<APDPlayerState>())
				if (auto* Clothing = GetClothing()) Clothing->ApplySelection(State->GetClothingSelection());
		}
	}
	Super::NativeOnDeactivated();
}

void UPDStationOutfitWidget::NativeDestruct()
{
	StopPreview();
	Super::NativeDestruct();
}

void UPDStationOutfitWidget::StartPreviewCamera()
{
	auto* Controller = GetOwningPlayer();
	auto* Pawn = GetOwningPlayerPawn();
	auto* World = GetWorld();
	if (PreviewCamera.IsValid() || !Controller || !Controller->IsLocalController() || !Controller->PlayerCameraManager
		|| !Pawn || !World || !World->GetGameState<APDStationGameState>()) return;

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Camera = World->SpawnActor<ACameraActor>(Params);
	if (!Camera) return;

	Camera->GetCameraComponent()->SetFieldOfView(55.f);
	Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
	Camera->AttachToActor(Pawn, FAttachmentTransformRules::KeepWorldTransform);
	PreviousViewTarget = Controller->GetViewTarget();
	PreviewCamera = Camera;
	PreviewPart = NAME_None;
	FramePreview(NAME_None);
	// The hub and the player's spawn may be far apart in the camp.
	Controller->SetViewTarget(Camera);
	Controller->PlayerCameraManager->StartCameraFade(1.f, 0.f, .22f, FLinearColor::Black, false, false);
}

void UPDStationOutfitWidget::FramePreview(const FName Part)
{
	auto* Camera = PreviewCamera.Get();
	const auto* Pawn = Camera ? Camera->GetAttachParentActor() : nullptr;
	if (!Pawn || (Part != NAME_None && Part == PreviewPart)) return;

	float Height = 0.f;
	float Distance = 4.05f;
	if (Part == MaskPart) { Height = .76f; Distance = 1.65f; }
	else if (Part == TEXT("UpperBody")) { Height = .40f; Distance = 2.42f; }
	else if (Part == TEXT("LowerBody")) { Height = -.40f; Distance = 2.86f; }
	else if (Part == TEXT("Gloves")) { Height = .02f; Distance = 2.5f; }

	const float HalfHeight = Pawn->GetSimpleCollisionHalfHeight();
	const FVector Focus = Pawn->GetActorLocation() + FVector::UpVector * (Height * HalfHeight);
	const FVector Face = Pawn->GetActorLocation() + FVector::UpVector * (.76f * HalfHeight);
	const FVector Front = FRotator(0.f, Pawn->GetActorRotation().Yaw, 0.f).Vector();
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(PDOutfitPreview), false, Pawn);
	FVector Location = Focus + Front.RotateAngleAxis(-18.f, FVector::UpVector) * (Distance * HalfHeight);
	float BestClearance = 0.f;
	for (const float Angle : {-18.f, 16.f, -45.f, 50.f, -74.f, 74.f})
	{
		const FVector Candidate = Focus + Front.RotateAngleAxis(Angle, FVector::UpVector) * (Distance * HalfHeight);
		FHitResult Hit;
		if (Pawn->GetWorld()->LineTraceSingleByChannel(Hit, Focus, Candidate, ECC_Visibility, Query))
		{
			if (Hit.Distance > BestClearance)
			{
				BestClearance = Hit.Distance;
				Location = Focus + (Candidate - Focus).GetSafeNormal() * FMath::Max(0.f, Hit.Distance - 8.f);
			}
			continue;
		}
		BestClearance = FVector::Distance(Focus, Candidate);
		Location = Candidate;
		if (Part == TEXT("LowerBody") || !Pawn->GetWorld()->LineTraceTestByChannel(Candidate, Face, ECC_Visibility, Query))
		{
			break;
		}
	}
	Camera->SetActorLocationAndRotation(Location, (Focus - Location).Rotation());
	PreviewPart = Part;
}

void UPDStationOutfitWidget::StopPreview()
{
	if (auto* HUD = HomeHUD.Get()) HUD->SetVisibility(HomeHUDVisibility);
	HomeHUD.Reset();
	auto* Camera = PreviewCamera.Get();
	if (!Camera) return;
	if (auto* Controller = GetOwningPlayer(); Controller && Controller->GetViewTarget() == Camera)
	{
		auto* Restore = PreviousViewTarget.Get();
		Controller->SetViewTarget(Restore ? Restore : Controller->GetPawn());
		if (Controller->PlayerCameraManager)
			Controller->PlayerCameraManager->StartCameraFade(1.f, 0.f, .22f, FLinearColor::Black, false, false);
	}
	Camera->Destroy();
	PreviewCamera.Reset();
	PreviousViewTarget.Reset();
}

UWidget* UPDStationOutfitWidget::NativeGetDesiredFocusTarget() const
{
	return Swatches.IsEmpty() ? GetWidgetFromName(TEXT("CloseButton")) : Swatches[0].Button.Get();
}

void UPDStationOutfitWidget::BuildSwatches()
{
	Swatches.Reset();
	const auto* Clothing = GetClothing();
	for (const auto& [Part, Field] : UPDClothingMaterialComponent::Parts)
	{
		const FString Prefix = Part.ToString();
		auto* Colors = Cast<UWrapBox>(GetWidgetFromName(FName(Prefix + TEXT("Colors"))));
		if (!Colors) continue;
		Colors->ClearChildren();
		const auto* Palette = Clothing ? Clothing->GetPalette(Part) : nullptr;
		if (auto* Row = GetWidgetFromName(FName(Prefix + TEXT("Row"))))
			Row->SetVisibility(Palette ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		if (!Palette || !SwatchClass) continue;
		const bool bDefaultIsBeige = Clothing->IsOptionDefaultMaterial(Part, BeigeSwatch);
		for (const auto& Option : Palette->Options)
		{
			if (Option.Id.IsNone() ? bDefaultIsBeige : !Option.Material) continue;
			auto* Button = CreateWidget<UPDButtonBase>(GetOwningPlayer(), SwatchClass);
			if (!Button) continue;
			Colors->AddChildToWrapBox(Button);
			Button->SetToolTipText(Option.Label);
			if (auto* Chip = Cast<UBorder>(Button->GetWidgetFromName(TEXT("SwatchColor")))) Chip->SetBrushColor(Option.Swatch);
			if (auto* Skull = Button->GetWidgetFromName(TEXT("SkullSwatch")))
				Skull->SetVisibility(Part == MaskPart && Option.Id == TEXT("Skull") ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			Swatches.Add({Button, Field, Option.Id, bDefaultIsBeige && Option.Id == BeigeSwatch});
			Button->OnClicked().AddWeakLambda(this, [this, Field, Part, Id = Option.Id]
			{
				auto* Preview = GetClothing();
				if (bSaving || !Preview) return;
				Selection.*Field = Id;
				Preview->ApplySelection(Selection);
				FramePreview(Part);
				if (auto* Status = Cast<UTextBlock>(GetWidgetFromName(TEXT("SaveStatus")))) Status->SetText(FText::GetEmpty());
				RefreshSelection();
			});
		}
	}
}

void UPDStationOutfitWidget::RefreshSelection()
{
	for (const auto& Swatch : Swatches)
	{
		if (auto* Button = Swatch.Button.Get())
		{
			Button->SetIsEnabled(!bSaving);
			const FName SelectedId = Selection.*Swatch.Field;
			const bool bSelected = SelectedId == Swatch.Id || (SelectedId.IsNone() && Swatch.bRepresentsDefault);
			if (auto* Frame = Button->GetWidgetFromName(TEXT("SelectionFrame")))
				Frame->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		}
	}
	if (auto* Save = GetWidgetFromName(TEXT("SaveButton")))
		Save->SetIsEnabled(!bSaving && !Swatches.IsEmpty());
}

void UPDStationOutfitWidget::HandleSaveResult(FName Request, bool bSuccess, const FString& Reason)
{
	if (Request != OutfitRequest || !bSaving) return;
	bSaving = false;
	if (bSuccess)
	{
		// Keep the confirmed preview while PlayerState replication catches up.
		bSaveConfirmed = true;
		DeactivateWidget();
		return;
	}
	if (auto* Status = Cast<UTextBlock>(GetWidgetFromName(TEXT("SaveStatus"))))
		Status->SetText(Reason.IsEmpty() ? NSLOCTEXT("PADO.StationOutfit", "Failed", "저장에 실패했습니다. 다시 시도하세요.") : FText::FromString(Reason));
	RefreshSelection();
}
