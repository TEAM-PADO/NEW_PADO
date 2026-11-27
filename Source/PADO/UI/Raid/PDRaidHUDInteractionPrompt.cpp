// Copyright PADO. All Rights Reserved.

#include "UI/Raid/PDRaidHUDWidget.h"

#include "Camera/PlayerCameraManager.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "CollisionQueryParams.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Core/Raid/PDCaveChargePoint.h"
#include "Core/Raid/PDFieldExitGate.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interaction/Component/PDInteractionComponent.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDUISettings.h"

void UPDRaidHUDWidget::RefreshTeammateName(const FGeometry& Geometry)
{
	auto* NameSlot = TeammateName ? Cast<UCanvasPanelSlot>(TeammateName->Slot) : nullptr;
	if (!NameSlot) return;
	const UWorld* World = GetWorld();
	const auto* Raid = World ? World->GetGameState<APDRaidGameState>() : nullptr;
	auto* Player = GetOwningPlayer();
	const auto* Pawn = Player ? Cast<APDCharacterBase>(Player->GetPawn()) : nullptr;
	const auto* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
	const auto* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	const FVector2D Size = Geometry.GetLocalSize();
	const auto Hide = [this] { TeammateName->SetVisibility(ESlateVisibility::Collapsed); };
	if (!Raid || !Raid->HasMatchStarted() || Raid->HasMatchEnded() || !Pawn || !Pawn->IsAlive()
		|| !Player->PlayerCameraManager || (UI && UI->IsWindowOpen()) || Size.GetMin() <= 0.f)
	{
		Hide();
		return;
	}

	const FVector Eye = Player->PlayerCameraManager->GetCameraLocation();
	const FVector2D Center = Size * .5;
	double Closest = FMath::Square(Size.GetMin() * .065);
	const APlayerState* Selected = nullptr;
	FVector2D LabelPosition = FVector2D::ZeroVector;
	for (const FPDRaidParticipant& Member : Raid->GetRaidParticipants())
	{
		const APlayerState* State = Member.PlayerState;
		const auto* Teammate = State ? Cast<APDCharacterBase>(State->GetPawn()) : nullptr;
		if (!Teammate || Teammate == Pawn || Member.bLeaving || Teammate->IsHidden() || State->GetPlayerName().IsEmpty()) continue;
		const UPDHealthComponent* Life = Teammate->GetHealthComponent();
		if (Life && !Life->IsAlive() && !Life->IsDowned()) continue;
		if (AllyMarkers.ContainsByPredicate([Teammate](const FAllyMarker& Marker) { return Marker.Body.Get() == Teammate; })) continue;
		const FVector Origin = Teammate->GetActorLocation();
		if (FVector::DistSquared(Eye, Origin) > FMath::Square(3500.f)) continue;

		const float HalfHeight = Teammate->GetSimpleCollisionHalfHeight();
		const FVector Head = Origin + FVector(0.f, 0.f, HalfHeight);
		FVector2D Body, AboveHead;
		if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Origin + FVector(0.f, 0.f, HalfHeight * .45f), Body, true)
			|| !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Head + FVector(0.f, 0.f, 10.f), AboveHead, true)
			|| AboveHead.X < 0 || AboveHead.Y < 0 || AboveHead.X >= Size.X || AboveHead.Y >= Size.Y) continue;
		const double Distance = FVector2D::DistSquared(Center, Body);
		if (Distance >= Closest) continue;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDTeammateNameVisibility), false, Pawn);
		Params.AddIgnoredActor(Teammate);
		if (World->LineTraceTestByChannel(Eye, Head, ECC_Visibility, Params)) continue;
		Selected = State;
		Closest = Distance;
		LabelPosition = AboveHead;
	}
	if (!Selected)
	{
		Hide();
		return;
	}
	const FString& Name = Selected->GetPlayerName();
	if (TeammateName->GetText().ToString() != Name) TeammateName->SetText(FText::AsCultureInvariant(Name));
	NameSlot->SetPosition(LabelPosition);
	TeammateName->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UPDRaidHUDWidget::RefreshAllyMarkers(const APDRaidGameState& Raid, const APDCharacterBase& Viewer, const FVector& Eye,
	TFunctionRef<bool(const FVector&, FVector2D&)> ProjectPosition)
{
	const APlayerState* ViewerState = Viewer.GetPlayerState();
	if (!ViewerState || LootPreviewDistance <= 0.f) return;
	for (const FPDRaidMapPosition& Position : Raid.GetRaidMapPositions())
	{
		if (!IsValid(Position.PlayerState) || Position.PlayerState == ViewerState) continue;
		const auto* Body = Position.Corpse ? Position.Corpse.Get() : Cast<APDCharacterBase>(Position.PlayerState->GetPawn());
		if (!IsValid(Body) || Body == &Viewer || Body->IsHidden()) continue;
		const auto* Health = Body->GetHealthComponent();
		if (!Health || Health->IsAlive()) continue;

		const auto* CorpseLoot = Body->GetCorpseLootComponent();
		const bool bDead = Health->IsDead();
		const FVector Location = bDead && CorpseLoot && CorpseLoot->IsCorpse() ? CorpseLoot->GetAccessLocation() : Body->GetActorLocation();
		if (FVector::DistSquared(Viewer.GetActorLocation(), Location) > FMath::Square(LootPreviewDistance)) continue;

		const FVector Anchor = Location + FVector(0.f, 0.f, bDead ? 42.f : Body->GetSimpleCollisionHalfHeight() + 10.f);
		FVector2D ScreenPosition;
		if (!ProjectPosition(Anchor, ScreenPosition)) continue;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAllyMarkerVisibility), false, &Viewer);
		Params.AddIgnoredActor(Body);
		if (GetWorld()->LineTraceTestByChannel(Eye, Anchor, ECC_Visibility, Params)) continue;
		AllyMarkers.Add({Body, ScreenPosition, Health->GetLifeState()});
	}
}

void UPDRaidHUDWidget::HideLootPrompt()
{
	LootPromptTarget.Reset();
	LootPromptName = FText::GetEmpty();
	LootPromptAction = FText::GetEmpty();
	if (LootPrompt && LootPrompt->GetVisibility() != ESlateVisibility::Collapsed)
	{
		LootPrompt->SetName(FText::GetEmpty());
		LootPrompt->SetPrompt(FText::GetEmpty(), false);
		LootPrompt->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPDRaidHUDWidget::RefreshLootPrompt(const FGeometry& Geometry, float DeltaSeconds)
{
	AllyMarkers.Reset();
	const UWorld* World = GetWorld();
	APlayerController* Player = GetOwningPlayer();
	auto* Character = Player ? Cast<APDCharacterBase>(Player->GetPawn()) : nullptr;
	const auto* Interaction = Character ? Character->GetInteractionComponent() : nullptr;
	const auto* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
	const auto* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	const auto* Raid = World ? World->GetGameState<APDRaidGameState>() : nullptr;
	const FName MenuMap = GetDefault<UPDUISettings>()->MainMenuMap;
	if (!World || !LootPrompt || !Player || !LocalPlayer || !Player->IsLocalController() || !Player->PlayerCameraManager || !Interaction || !Character->IsAlive()
		|| (UI && UI->IsWindowOpen()) || (Raid && (!Raid->HasMatchStarted() || Raid->HasMatchEnded()))
		|| (!MenuMap.IsNone() && World->GetMapName().EndsWith(MenuMap.ToString())))
	{
		LootPromptRefreshRemaining = 0.f;
		HideLootPrompt();
		return;
	}

	constexpr float RefreshInterval = 1.f / 30.f;
	LootPromptRefreshRemaining -= DeltaSeconds;
	const bool bRefreshTarget = LootPromptRefreshRemaining <= UE_KINDA_SMALL_NUMBER || LootPromptTarget.IsStale() || LootPromptPawn.Get() != Character;
	LootPromptPawn = Character;
	if (!Raid && !bRefreshTarget && !LootPromptTarget.IsValid()) return;

	const FVector2D Size = Geometry.GetLocalSize();
	int32 ViewportWidth = 0, ViewportHeight = 0;
	Player->GetViewportSize(ViewportWidth, ViewportHeight);
	const FVector2D ViewportSize(ViewportWidth, ViewportHeight);
	const FVector2D PlayerSize = ViewportSize * FVector2D(LocalPlayer->Size);
	if (PlayerSize.X <= 0.f || PlayerSize.Y <= 0.f || Size.X <= 0.f || Size.Y <= 0.f)
	{
		LootPromptRefreshRemaining = 0.f;
		HideLootPrompt();
		return;
	}

	FVector2D Position = FVector2D::ZeroVector;
	const FVector2D ViewportOrigin = ViewportSize * FVector2D(LocalPlayer->Origin);
	const auto ProjectPosition = [&](const FVector& Anchor, FVector2D& OutPosition)
	{
		FVector2D ScreenPosition;
		if (!Player->ProjectWorldLocationToScreen(Anchor, ScreenPosition)) return false;
		// Convert from physical pixels to this local player's HUD geometry.
		const FVector2D CandidatePosition = (ScreenPosition - ViewportOrigin) / PlayerSize * Size;
		if (CandidatePosition.X < 0.f || CandidatePosition.Y < 0.f || CandidatePosition.X >= Size.X || CandidatePosition.Y >= Size.Y)
			return false;
		OutPosition = CandidatePosition;
		return true;
	};
	if (Raid) RefreshAllyMarkers(*Raid, *Character, Player->PlayerCameraManager->GetCameraLocation(), ProjectPosition);
	if (!bRefreshTarget)
	{
		if (!LootPromptTarget.IsValid()) return;
		// Follow camera and actor movement each frame without repeating overlap and visibility queries.
		if (ProjectPosition(LootPromptTarget->GetActorLocation() + LootPromptAnchorOffset, Position)) PositionLootPrompt(Position, Size);
		else HideLootPrompt();
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(PD_RaidHUD_LootPromptTarget);
	LootPromptRefreshRemaining = RefreshInterval;
	AActor* Target = nullptr;
	UPrimitiveComponent* AimedComponent = nullptr;
	const bool bHasTarget = Interaction->FindInteractionTarget(Target, AimedComponent);
	const auto* Gate = Cast<APDFieldExitGate>(Target);
	const auto* ChargePoint = Cast<APDCaveChargePoint>(Target);
	// The gate's CanInteract has already checked the offset console that E will use.
	const bool bReady = bHasTarget && (Gate || Interaction->CanReachTarget(Target));
	FVector VisibleAnchor = FVector::ZeroVector;
	FText Name, Action;
	const auto ProjectAnchor = [&](AActor* Candidate, const FVector& Anchor)
	{
		FVector2D CandidatePosition;
		if (!ProjectPosition(Anchor, CandidatePosition)) return false;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDInteractionPromptVisibility), false, Character);
		Params.AddIgnoredActor(Candidate);
		if (World->LineTraceTestByChannel(Player->PlayerCameraManager->GetCameraLocation(), Anchor, ECC_Visibility, Params))
		{
			return false;
		}
		VisibleAnchor = Anchor;
		Position = CandidatePosition;
		return true;
	};
	const auto ProjectLoot = [&](AActor* Candidate, UPrimitiveComponent* Component)
	{
		const auto* Item = Cast<APDWorldItemActor>(Candidate);
		const auto* Box = Cast<APDLootBoxActor>(Candidate);
		if (!Item && !Box && !Candidate->FindComponentByClass<UPDCorpseLootComponent>()) return false;
		if (!bReady && Interaction->GetDistanceToTarget(Candidate) <= Interaction->GetInteractionReach()) return false;
		if (!bReady && !Item && !Box && AllyMarkers.ContainsByPredicate([Candidate](const FAllyMarker& Marker)
			{ return Marker.Body.Get() == Candidate && Marker.LifeState == EPDLifeState::Dead; })) return false;

		const UPDCorpseLootComponent* Corpse = nullptr;
		if (Item)
		{
			if (!Item->CanBePickedUp()) return false;
		}
		else
		{
			FPDInteractionContextStruct Context;
			Context.Instigator = Character;
			Context.AimedComponent = Component;
			const UObject* Interactable = UPDInteractionComponent::FindInteractable(Candidate, Context);
			Corpse = Cast<UPDCorpseLootComponent>(Interactable);
			if (Box ? Interactable != Box : (!Corpse || Corpse->GetContainer().IsEmpty())) return false;
		}

		FVector Anchor;
		if (Corpse)
		{
			Anchor = Corpse->GetAccessLocation() + FVector(0.f, 0.f, 18.f);
		}
		else
		{
			FVector Center, Extent;
			Candidate->GetActorBounds(true, Center, Extent);
			Anchor = Center + FVector(0.f, 0.f, Extent.Z + 18.f);
		}
		if (!ProjectAnchor(Candidate, Anchor))
		{
			return false;
		}
		if (!bReady) return true;

		if (Item)
		{
			const auto Instance = Item->GetItemInstance();
			Name = PDInventoryUI::GetDisplayName(Item->GetItemDefinition(), Instance);
			FFormatNamedArguments Args;
			Args.Add(TEXT("Count"), FText::AsNumber(Instance.Quantity));
			Action = FText::Format(UPDInteractionPromptWidget::Text(TEXT("Prompt.Pickup")), Args);
		}
		else if (Box)
		{
			Name = Box->GetLootContainer() ? Box->GetLootContainer()->GetDisplayName() : FText::GetEmpty();
			if (Name.IsEmpty()) Name = UPDInteractionPromptWidget::Text(TEXT("Prompt.LootBoxName"));
			Action = UPDInteractionPromptWidget::Text(TEXT("Prompt.Open"));
		}
		else
		{
			Name = Corpse->GetDisplayName();
			Action = UPDInteractionPromptWidget::Text(TEXT("Prompt.Search"));
		}
		return true;
	};
	// E로 선택된 대상이 우선이다. 발견 범위는 전리품 안내에만 사용한다.
	bool bShow;
	if (bReady && Gate)
	{
		bShow = ProjectAnchor(Target, Gate->GetConsolePromptLocation());
		Name = NSLOCTEXT("PADO.FieldExit", "Name", "필드 탈출구");
		Action = NSLOCTEXT("PADO.FieldExit", "Activate", "탈출구 가동");
	}
	else if (bReady && ChargePoint)
	{
		bShow = ProjectAnchor(Target, ChargePoint->GetActorLocation() + FVector(0, 0, 42));
		Name = ChargePoint->GetEntranceName();
		Action = NSLOCTEXT("PADO.CaveCharge", "Install", "TNT 설치");
	}
	else
	{
		bShow = bReady ? ProjectLoot(Target, AimedComponent)
			: Interaction->FindInteractionPreviewTarget(LootPreviewDistance, ProjectLoot, Target);
	}
	if (!bShow)
	{
		HideLootPrompt();
		return;
	}
	LootPromptTarget = Target;
	LootPromptAnchorOffset = VisibleAnchor - Target->GetActorLocation();
	if (!LootPrompt->IsVisible() || !LootPromptName.EqualTo(Name) || !LootPromptAction.EqualTo(Action) || LootPrompt->IsPromptVisible() != bReady)
	{
		LootPrompt->SetName(Name);
		LootPrompt->SetPrompt(Action, bReady);
		LootPrompt->SetVisibility(ESlateVisibility::HitTestInvisible);
		LootPrompt->ForceLayoutPrepass();
		LootPromptName = MoveTemp(Name);
		LootPromptAction = MoveTemp(Action);
	}
	PositionLootPrompt(Position, Size);
}

void UPDRaidHUDWidget::PositionLootPrompt(FVector2D Position, const FVector2D& Size)
{
	constexpr float Margin = 8.f;
	const FVector2D Inset = (LootPrompt->GetDesiredSize() * .5 + FVector2D(Margin)).ComponentMin(Size * .5);
	Position.X = FMath::Clamp(Position.X, Inset.X, Size.X - Inset.X);
	Position.Y = FMath::Clamp(Position.Y, Inset.Y, Size.Y - Inset.Y);
	LootPrompt->FitLootDetailsToViewport(Position, Size, Margin);
	if (auto* PromptSlot = Cast<UCanvasPanelSlot>(LootPrompt->Slot); PromptSlot && !PromptSlot->GetPosition().Equals(Position))
		PromptSlot->SetPosition(Position);
}
