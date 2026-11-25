#include "UI/Station/PDStationHUDWidget.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "CollisionQueryParams.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/VerticalBox.h"
#include "Character/PDPlayerController.h"
#include "CommonTextBlock.h"
#include "Core/Station/PDStationGameState.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "InputCoreTypes.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "GameFramework/PlayerState.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "UI/NPC/Enum/PDQuestMarker.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDQuestEvaluation.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "UI/NPC/Service/PDServiceViewModel.h"
#include "UI/Common/PDButtonBase.h"
#include "UI/Common/PDUIAuthoredLayout.h"
#include "UI/PDUISubsystem.h"
#include "UI/Station/PDStationWidgetHelpers.h"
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
	PlayerNameTemplate = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("PlayerNameTemplate"));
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
	Bind(TEXT("HubTrashButton"), [this]
	{
		if (auto* Controller = GetOwningPlayer())
			if (auto* Commands = Controller->FindComponentByClass<UPDInventoryCommandComponent>())
				Commands->RequestOpenStationTrash();
	});
	Bind(TEXT("HubDirectoryBack"), [this] { ShowTraderDirectory(false); });
	Bind(TEXT("HubDepartureButton"), [this]
	{
		if (ViewModel && ViewModel->IsLocalReady()) { ViewModel->RequestToggleReady(); return; }
		if (auto* Player = GetOwningLocalPlayer())
			if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->OpenStationLoadoutReview();
	});
	Bind(TEXT("HubInventoryButton"), [this]
	{
		if (auto* Controller = Cast<APDPlayerController>(GetOwningPlayer())) Controller->RequestToggleInventory();
	});
	Bind(TEXT("HubBackButton"),[this]{NativeOnHandleBackAction();});
	Bind(TEXT("HubPartyButton"),[this]{if(auto* Player=GetOwningLocalPlayer())if(auto* UI=Player->GetSubsystem<UPDUISubsystem>())UI->OpenStationParty();});
	Bind(TEXT("HubOutfitButton"), [this]
	{
		if (auto* Player = GetOwningLocalPlayer())
			if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->OpenStationOutfit(OutfitScreenClass);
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

void UPDStationHUDWidget::UpdatePlayerNames(const FGeometry& Geometry)
{
	auto* Canvas = PlayerNameTemplate ? Cast<UCanvasPanel>(PlayerNameTemplate->GetParent()) : nullptr;
	const auto* DesignSlot = Canvas ? Cast<UCanvasPanelSlot>(PlayerNameTemplate->Slot) : nullptr;
	if (!DesignSlot) return;
	int32 VisibleCount = 0;
	const UWorld* World = GetWorld();
	const auto* Station = World ? World->GetGameState<APDStationGameState>() : nullptr;
	auto* Controller = GetOwningPlayer();
	const APawn* OwnPawn = Controller ? Controller->GetPawn() : nullptr;
	const auto* LocalPlayer = GetOwningLocalPlayer();
	const auto* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	const FVector2D Size = Geometry.GetLocalSize();
	if (Station && OwnPawn && Controller->PlayerCameraManager && IsActivated() && !bTraderDirectoryOpen
		&& Station->IsPlayerInCamp(OwnPawn->GetPlayerState()) && (!UI || !UI->IsWindowOpen()) && Size.GetMin() > 0.f)
	{
		const FVector Eye = Controller->PlayerCameraManager->GetCameraLocation();
		for (const APlayerState* State : Station->PlayerArray)
		{
			const APawn* Pawn = State ? State->GetPawn() : nullptr;
			if (!Pawn || Pawn->IsHidden() || State->GetPlayerName().IsEmpty() || !Station->IsPlayerInCamp(State)) continue;
			const FVector Head = Pawn->GetActorLocation() + FVector(0., 0., Pawn->GetSimpleCollisionHalfHeight());
			FVector2D Position;
			if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Controller, Head + FVector(0., 0., 15.), Position, true)
				|| Position.X < 0. || Position.Y < 0. || Position.X >= Size.X || Position.Y >= Size.Y) continue;
			const FCollisionQueryParams Params(SCENE_QUERY_STAT(PDStationPlayerName), false, Pawn);
			if (World->LineTraceTestByChannel(Eye, Head, ECC_Visibility, Params)) continue;

			if (!PlayerNameLabels.IsValidIndex(VisibleCount))
			{
				auto* Label = PDUIAuthored::Clone(*this, PlayerNameTemplate.Get());
				if (!Label) continue;
				auto* LabelSlot = Canvas->AddChildToCanvas(Label);
				LabelSlot->SetAlignment(DesignSlot->GetAlignment());
				LabelSlot->SetAutoSize(DesignSlot->GetAutoSize());
				LabelSlot->SetZOrder(DesignSlot->GetZOrder());
				PlayerNameLabels.Add(Label);
			}
			auto* Label = PlayerNameLabels[VisibleCount++].Get();
			auto* LabelSlot = CastChecked<UCanvasPanelSlot>(Label->Slot);
			const FString& Name = State->GetPlayerName();
			if (Label->GetText().ToString() != Name) Label->SetText(FText::AsCultureInvariant(Name));
			if (!LabelSlot->GetPosition().Equals(Position, .1f)) LabelSlot->SetPosition(Position);
			Label->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
	}
	for (int32 Index = VisibleCount; Index < PlayerNameLabels.Num(); ++Index)
		PlayerNameLabels[Index]->SetVisibility(ESlateVisibility::Collapsed);
}

void UPDStationHUDWidget::UpdateTraderMarkers(const FGeometry& Geometry)
{
	if (!bTraderDirectoryOpen) return;
	const auto* Surface=GetWidgetFromName(TEXT("HubDirectorySurface"));
	const FGeometry& Space=Surface?Surface->GetCachedGeometry():Geometry;
	for (int32 Index = 0; Index < TraderEntrances.Num(); ++Index)
	{
		const auto* Entrance = TraderEntrances[Index].Get();
		FVector2D Point;
		if (!Entrance || !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(GetOwningPlayer(), Entrance->GetActorLocation(), Point, true)) continue;
		Point=Space.AbsoluteToLocal(Geometry.LocalToAbsolute(Point));
		const auto Find = [this, Index](const TCHAR* Prefix) { return GetWidgetFromName(FName(*FString::Printf(TEXT("%s%d"), Prefix, Index))); };
		if (auto* Dot = Find(TEXT("TraderDot")))
			if (auto* DotSlot = Cast<UCanvasPanelSlot>(Dot->Slot)) DotSlot->SetPosition(Point);
		auto* Card = Find(TEXT("TraderCard"));
		auto* Line = Find(TEXT("TraderLine"));
		auto* Tail = Find(TEXT("TraderLineB"));
		if (!Card || !Card->IsVisible() || !Line) continue;
		const auto& CardGeometry = Card->GetCachedGeometry();
		const FVector2D TopLeft = Space.AbsoluteToLocal(CardGeometry.LocalToAbsolute(FVector2D::ZeroVector));
		const FVector2D CardSize = CardGeometry.GetLocalSize();
		const bool bToLeft = Point.X < TopLeft.X + CardSize.X * .5f;
		const FVector2D End = TopLeft + FVector2D(bToLeft ? 0.f : CardSize.X, CardSize.Y * .5f);
		const FVector2D Bend = Tail ? End + FVector2D(bToLeft ? -48.f : 48.f, 0.f) : End;
		const auto Segment = [](UWidget* Widget, FVector2D From, FVector2D To)
		{
			if (!Widget) return;
			if (auto* Slot = Cast<UCanvasPanelSlot>(Widget->Slot))
			{
				const FVector2D Center = (From + To) * .5f;
				const FVector2D Size((To - From).Size(), 2.5f);
				if (!Slot->GetPosition().Equals(Center, .1f)) Slot->SetPosition(Center);
				if (!Slot->GetSize().Equals(Size, .1f)) Slot->SetSize(Size);
				Widget->SetRenderTransformAngle(FMath::RadiansToDegrees(FMath::Atan2(To.Y - From.Y, To.X - From.X)));
			}
		};
		Segment(Line, Point, Bend); Segment(Tail, Bend, End);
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

bool UPDStationHUDWidget::HandleScreenBackAction()
{
	if (bTraderDirectoryOpen) { ShowTraderDirectory(false); return true; }
	if (MenuCamera.IsValid())
	{
		if (auto* Player = GetOwningLocalPlayer())
			if (auto* UI = Player->GetSubsystem<UPDUISubsystem>()) UI->OpenGameMenu();
		return true;
	}
	return Super::HandleScreenBackAction();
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
	BindQuestInventory();
	if (auto* Credits = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("HubCreditsText")))
		Credits->SetText(MenuServices.IsValid()
			? FText::AsNumber(MenuServices->GetRuntimeState().Money) : FText::FromString(TEXT("—")));
	if (const auto* Service = MenuServices.Get())
	{
		const auto& Progress = Service->GetRuntimeState();
		TArray<FName> Active;
		ObjectiveQuestButtons.Reset();
		const auto* Quests = Service->GetServiceQuests();
		for (const FName Id : Progress.AcceptedQuests)
		{
			if (Progress.CompletedQuests.Contains(Id)) continue;
			if(Quests && Quests->FindRow<FPDServiceQuestData>(Id,TEXT("Station objective"),false)) Active.AddUnique(Id);
		}
		const int32 ActiveCount=Active.Num();
		if(Quests) Active.Sort([Quests](FName A,FName B)
		{
			const auto* QA=Quests->FindRow<FPDServiceQuestData>(A,TEXT("Quest ordering"),false);
			const auto* QB=Quests->FindRow<FPDServiceQuestData>(B,TEXT("Quest ordering"),false);
			return QA->DisplayOrder==QB->DisplayOrder ? A.LexicalLess(B) : QA->DisplayOrder<QB->DisplayOrder;
		});
		if(auto* List=PDUIAuthored::Find<UVerticalBox>(*this,TEXT("HubObjectiveList")))
		{
			List->ClearChildren();
			auto* Prototype=GetWidgetFromName(TEXT("ObjectiveLine"));
			if(Active.IsEmpty()) Active.Add(NAME_None);
			for(FName Id:Active)
			{
				auto* Row=Prototype ? PDUIAuthored::CloneBranch(*this,*Prototype) : nullptr;if(!Row) continue;
				Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);List->AddChildToVerticalBox(Row);
				PDUIAuthored::CopyVerticalSlot(*Prototype,*Row);
				const auto* Quest=Quests && !Id.IsNone() ? Quests->FindRow<FPDServiceQuestData>(Id,TEXT("Station quest row"),false) : nullptr;
				const FName Npc=Quest ? Quest->NpcId : NAME_None;
				if(auto* Button=Cast<UPDButtonBase>(PDUIAuthored::FindDescendant(*Row,TEXT("HubObjectiveButton"))))
				{
					Button->SetButtonText(Quest ? UPDServiceViewModel::Text(*Quest->TitleKey.ToString()) : NSLOCTEXT("PADO.Station","NextQuest","상인에게서 다음 의뢰를 확인하세요"));
					Button->SetIsEnabled(Quest!=nullptr);
					if (Quest) ObjectiveQuestButtons.Add(Id, Button);
					Button->OnClicked().AddWeakLambda(this,[this,Npc,Id]
					{if(auto* Player=GetOwningLocalPlayer()) if(auto* UI=Player->GetSubsystem<UPDUISubsystem>()) UI->OpenStationQuest(Npc,Id);});
				}
				if(auto* Portrait=Cast<UImage>(PDUIAuthored::FindDescendant(*Row,TEXT("HubObjectivePortrait"))))
				{
					const auto* Texture=ObjectivePortraits.Find(Npc);
					if(Texture && *Texture) {auto Brush=Portrait->GetBrush();Brush.SetResourceObject(*Texture);Portrait->SetBrush(Brush);}
					Portrait->SetVisibility(Texture && *Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
				}
			}
		}
		if (auto* Label = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("HubObjectiveStatus")))
			Label->SetText(FText::Format(NSLOCTEXT("PADO.Station", "QuestOverview", "진행 중 {0}  ·  완료 {1}"), FText::AsNumber(ActiveCount), FText::AsNumber(Progress.CompletedQuests.Num())));
	}
	RefreshQuestNotifications();
	const bool bAvailable = ViewModel->IsInStation() && !ViewModel->IsLocalLeaving()
		&& ViewModel->GetPhase() == EPDStationPhase::StationOpen;
	if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("HubTrashButton")))
		Button->SetIsEnabled(bAvailable && !ViewModel->IsLocalReady());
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
		const bool bReady = ViewModel->IsLocalReady();
		const bool bCanCancel = ViewModel->CanToggleReady() && !ViewModel->IsExitVoteActive();
		Button->SetIsEnabled(bAvailable && (bReady ? bCanCancel : ViewModel->CanReviewLoadout()));
		Button->SetButtonText(bReady ? INVTEXT("준비 취소") : INVTEXT("준비"));
	}
	RefreshMenuDestinations();
	if (ReadyHintText) ReadyHintText->SetVisibility(ESlateVisibility::Collapsed);
}

void UPDStationHUDWidget::SelectMenuDestination(int32 Index)
{
	if (!ViewModel || ViewModel->IsLocalReady() || ViewModel->IsDepartureWaiting()) return;
	for (const auto& Region : ViewModel->GetRegions())
	{
		if (!Region.bContentAvailable || Index-- != 0) continue;
		if (Region.Id != ViewModel->GetSelectedRegionId())
			ViewModel->RequestSelection(EPDStationSelectionKind::Region, Region.Id);
		return;
	}
}

void UPDStationHUDWidget::RefreshMenuDestinations()
{
	auto* List = PDUIAuthored::Find<UVerticalBox>(*this, TEXT("HubDestinationList"));
	auto* Template = GetWidgetFromName(TEXT("HubDestinationRowTemplate"));
	if (!List || !Template || !ViewModel) return;

	const bool bCanSelect = ViewModel->CanSelectRegion() && !ViewModel->IsLocalReady() && !ViewModel->IsDepartureWaiting();
	const FName Selected = ViewModel->GetSelectedRegionId();
	int32 Index = 0;
	for (const auto& Region : ViewModel->GetRegions())
	{
		if (!Region.bContentAvailable) continue;
		auto* Row = List->GetChildAt(Index);
		if (!Row)
		{
			Row = PDUIAuthored::CloneBranch(*this, *Template);
			if (!Row) break;
			auto* Button = Cast<UPDButtonBase>(PDUIAuthored::FindDescendant(*Row, TEXT("HubDestinationButton")));
			if (!Button) break;
			Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			List->AddChildToVerticalBox(Row);
			PDUIAuthored::CopyVerticalSlot(*Template, *Row);
			Button->OnClicked().AddWeakLambda(this, [this, Index] { SelectMenuDestination(Index); });
		}
		const bool bSelected = Region.Id == Selected;
		const bool bLocked = Region.AccessCode == EPDRegionAccessCode::Locked;
		if (auto* Button = Cast<UPDButtonBase>(PDUIAuthored::FindDescendant(*Row, TEXT("HubDestinationButton"))))
		{
			Button->SetIsLocked(!bCanSelect || !Region.bAvailable || bSelected);
			Button->SetToolTipText(Region.UnavailableReason.IsEmpty() ? Region.Name : Region.UnavailableReason);
		}
		if (auto* Name = Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row, TEXT("RegionNameText"))))
			Name->SetText(Region.Name);
		if (auto* Art = Cast<UImage>(PDUIAuthored::FindDescendant(*Row, TEXT("RegionImage"))))
		{
			Art->SetBrush(PDStationUI::RegionThumbnail(Region));
			Art->SetOpacity(Region.bAvailable ? 1.f : .55f);
		}
		if (auto* Bounds = PDUIAuthored::FindDescendant(*Row, TEXT("RegionImageSize")))
			Bounds->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (auto* Frame = PDUIAuthored::FindDescendant(*Row, TEXT("HubDestinationSelection")))
			Frame->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (auto* Lock = PDUIAuthored::FindDescendant(*Row, TEXT("HubDestinationLock")))
			Lock->SetVisibility(bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (auto* Check = PDUIAuthored::FindDescendant(*Row, TEXT("HubDestinationCheck")))
			Check->SetVisibility(bSelected && Region.bAvailable ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (auto* State = Cast<UCommonTextBlock>(PDUIAuthored::FindDescendant(*Row, TEXT("HubDestinationState"))))
		{
			State->SetText(bLocked ? INVTEXT("잠김") : INVTEXT("선택 불가"));
			State->SetVisibility(Region.bAvailable ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
		++Index;
	}
	while (List->GetChildrenCount() > Index) List->RemoveChildAt(List->GetChildrenCount() - 1);

	if (auto* Hint = PDUIAuthored::Find<UCommonTextBlock>(*this, TEXT("HubDestinationHint")))
	{
		FText Text;
		if (Index == 0) Text = UPDStationViewModel::Text(TEXT("Station.Region.Waiting"));
		else if (ViewModel->IsSelectionPending()) Text = INVTEXT("목적지를 확인하는 중입니다.");
		else if (bCanSelect && ViewModel->GetReadyCount() > 0) Text = INVTEXT("목적지를 바꾸면 원정대의 준비가 해제됩니다.");
		else if (!ViewModel->IsLocalHost()) Text = INVTEXT("목적지는 방장이 선택합니다.");
		Hint->SetText(Text);
		Hint->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UPDStationHUDWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	if (MenuCamera.IsValid()) SetVisibility(ESlateVisibility::Visible);
	RefreshMenuHub();
}

bool UPDStationHUDWidget::BindQuestInventory()
{
	auto* Controller = GetOwningPlayer();
	auto* Inventory = Controller && Controller->PlayerState ? Controller->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	if (Inventory == QuestInventory.Get()) return false;
	if (auto* Previous = QuestInventory.Get()) Previous->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleQuestInventoryChanged);
	QuestInventory = Inventory;
	if (Inventory) Inventory->OnInventoryChanged.AddUniqueDynamic(this, &ThisClass::HandleQuestInventoryChanged);
	return Inventory != nullptr;
}

void UPDStationHUDWidget::HandleQuestInventoryChanged()
{
	RefreshQuestNotifications();
}

void UPDStationHUDWidget::RefreshQuestNotifications()
{
	const auto* Service = MenuServices.Get();
	for (const auto& Entry : ObjectiveQuestButtons)
	{
		if (auto* Button = Entry.Value.Get())
		{
			const bool bReady = Service && Service->EvaluateQuest(Entry.Key).bReadyToSubmit;
			Button->SetQuestNotification(bReady ? EPDQuestMarker::Ready : EPDQuestMarker::None, true);
		}
	}
	EPDQuestMarker Aggregate = EPDQuestMarker::None;
	const FName Ids[] = {TEXT("NPC_Supplier"), TEXT("NPC_Blacksmith"), TEXT("NPC_CoreSpecialist")};
	const TCHAR* Buttons[] = {TEXT("HubSupplierButton"), TEXT("HubBlacksmithButton"), TEXT("HubCoreSpecialistButton")};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Ids); ++Index)
	{
		EPDQuestMarker Marker = EPDQuestMarker::None;
		if (Service)
			for (TActorIterator<APDServiceNPC> It(GetWorld()); It; ++It)
				if (It->ActorHasTag(TEXT("PD.Station.MenuService")) && It->GetDataHandle().RowName == Ids[Index])
				{
					Marker = PDServiceNPCUI::GetQuestMarker(**It, *Service, QuestInventory.Get());
					break;
				}
		if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, Buttons[Index])) Button->SetQuestNotification(Marker);
		if (static_cast<uint8>(Marker) > static_cast<uint8>(Aggregate)) Aggregate = Marker;
	}
	if (auto* Button = PDUIAuthored::Find<UPDButtonBase>(*this, TEXT("HubTradersButton"))) Button->SetQuestNotification(Aggregate);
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
