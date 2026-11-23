// Copyright PADO. All Rights Reserved.

#include "UI/Raid/PDRaidHUDWidget.h"

#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Character/PDCharacterBase.h"
#include "Components/CanvasPanelSlot.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Interaction/Component/PDInteractionComponent.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "UI/Inventory/PDInventoryUIUtils.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/PDUISubsystem.h"
#include "UI/PDUISettings.h"

void UPDRaidHUDWidget::HideLootPrompt()
{
	LootPromptTarget.Reset();
	if (LootPrompt)
	{
		LootPrompt->SetName(FText::GetEmpty());
		LootPrompt->SetPrompt(FText::GetEmpty(), false);
		LootPrompt->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UPDRaidHUDWidget::RefreshLootPrompt(const FGeometry& Geometry)
{
	APlayerController* Player = GetOwningPlayer();
	auto* Character = Player ? Cast<APDCharacterBase>(Player->GetPawn()) : nullptr;
	const auto* Interaction = Character ? Character->GetInteractionComponent() : nullptr;
	const auto* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
	const auto* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	const auto* Raid = GetWorld() ? GetWorld()->GetGameState<APDRaidGameState>() : nullptr;
	const FName MenuMap = GetDefault<UPDUISettings>()->MainMenuMap;
	if (!LootPrompt || !Player || !LocalPlayer || !Player->IsLocalController() || !Player->PlayerCameraManager || !Interaction || !Character->IsAlive()
		|| (UI && UI->IsWindowOpen()) || (Raid && (!Raid->HasMatchStarted() || Raid->HasMatchEnded()))
		|| (!MenuMap.IsNone() && GetWorld()->GetMapName().EndsWith(MenuMap.ToString())))
	{
		HideLootPrompt();
		return;
	}

	const FVector2D Size = Geometry.GetLocalSize();
	int32 ViewportWidth = 0, ViewportHeight = 0;
	Player->GetViewportSize(ViewportWidth, ViewportHeight);
	const FVector2D ViewportSize(ViewportWidth, ViewportHeight);
	const FVector2D PlayerSize = ViewportSize * FVector2D(LocalPlayer->Size);
	if (PlayerSize.X <= 0.f || PlayerSize.Y <= 0.f)
	{
		HideLootPrompt();
		return;
	}

	AActor* Target = nullptr;
	UPrimitiveComponent* AimedComponent = nullptr;
	const bool bReady = Interaction->FindInteractionTarget(Target, AimedComponent) && Interaction->CanReachTarget(Target);
	FVector2D Position = FVector2D::ZeroVector;
	FText Name, Action;
	const auto ProjectLoot = [&](AActor* Candidate, UPrimitiveComponent* Component)
	{
		const auto* Item = Cast<APDWorldItemActor>(Candidate);
		const auto* Box = Cast<APDLootBoxActor>(Candidate);
		if (!Item && !Box && !Candidate->FindComponentByClass<UPDCorpseLootComponent>()) return false;
		if (!bReady && Interaction->GetDistanceToTarget(Candidate) <= Interaction->GetInteractionReach()) return false;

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
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDLootPromptVisibility), false, Character);
		Params.AddIgnoredActor(Candidate);
		FVector2D ScreenPosition;
		if (GetWorld()->LineTraceTestByChannel(Player->PlayerCameraManager->GetCameraLocation(), Anchor, ECC_Visibility, Params)
			|| !Player->ProjectWorldLocationToScreen(Anchor, ScreenPosition))
		{
			return false;
		}
		// 현재 로컬 플레이어의 화면 원점과 HUD 크기로 변환해 DPI와 분할 화면을 반영한다.
		const FVector2D CandidatePosition = (ScreenPosition - ViewportSize * FVector2D(LocalPlayer->Origin)) / PlayerSize * Size;
		if (CandidatePosition.X < 0.f || CandidatePosition.Y < 0.f || CandidatePosition.X >= Size.X || CandidatePosition.Y >= Size.Y)
		{
			return false;
		}
		Position = CandidatePosition;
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
	// E로 선택된 대상이 우선이다. 발견 범위는 HUD에서만 사용한다.
	const bool bShow = bReady ? ProjectLoot(Target, AimedComponent)
		: Interaction->FindInteractionPreviewTarget(LootPreviewDistance, ProjectLoot, Target);
	if (!bShow)
	{
		HideLootPrompt();
		return;
	}
	LootPromptTarget = Target;
	LootPrompt->SetName(Name);
	LootPrompt->SetPrompt(Action, bReady);
	LootPrompt->SetVisibility(ESlateVisibility::HitTestInvisible);
	LootPrompt->ForceLayoutPrepass();
	constexpr float Margin = 8.f;
	const FVector2D Inset = (LootPrompt->GetDesiredSize() * .5 + FVector2D(Margin)).ComponentMin(Size * .5);
	Position.X = FMath::Clamp(Position.X, Inset.X, Size.X - Inset.X);
	Position.Y = FMath::Clamp(Position.Y, Inset.Y, Size.Y - Inset.Y);
	LootPrompt->FitLootDetailsToViewport(Position, Size, Margin);
	if (auto* PromptSlot = Cast<UCanvasPanelSlot>(LootPrompt->Slot)) PromptSlot->SetPosition(Position);
}
