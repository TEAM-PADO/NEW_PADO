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

	AActor* Target = nullptr;
	UPrimitiveComponent* AimedComponent = nullptr;
	// E 입력과 같은 조회다. 표시 가능한 다른 대상으로 재검색하지 않는다.
	if (!Interaction->FindInteractionTarget(Target, AimedComponent) || !IsValid(Target) || !Interaction->CanReachTarget(Target))
	{
		HideLootPrompt();
		return;
	}
	FText Name, Action;
	const UPDCorpseLootComponent* Corpse = nullptr;
	if (const auto* Item = Cast<APDWorldItemActor>(Target))
	{
		const auto Instance = Item->GetItemInstance();
		Name = PDInventoryUI::GetDisplayName(Item->GetItemDefinition(), Instance);
		FFormatNamedArguments Args;
		Args.Add(TEXT("Count"), FText::AsNumber(Instance.Quantity));
		Action = FText::Format(UPDInteractionPromptWidget::Text(TEXT("Prompt.Pickup")), Args);
	}
	else if (const auto* Box = Cast<APDLootBoxActor>(Target))
	{
		Name = Box->GetLootContainer() ? Box->GetLootContainer()->GetDisplayName() : FText::GetEmpty();
		if (Name.IsEmpty()) Name = UPDInteractionPromptWidget::Text(TEXT("Prompt.LootBoxName"));
		Action = UPDInteractionPromptWidget::Text(TEXT("Prompt.Open"));
	}
	else
	{
		FPDInteractionContextStruct Context;
		Context.Instigator = Character;
		Context.AimedComponent = AimedComponent;
		Corpse = Cast<UPDCorpseLootComponent>(UPDInteractionComponent::FindInteractable(Target, Context));
		if (!Corpse || Corpse->GetContainer().IsEmpty())
		{
			HideLootPrompt();
			return;
		}
		Name = Corpse->GetDisplayName();
		Action = UPDInteractionPromptWidget::Text(TEXT("Prompt.Search"));
	}

	FVector Anchor;
	if (Corpse)
	{
		Anchor = Corpse->GetAccessLocation() + FVector(0.f, 0.f, 18.f);
	}
	else
	{
		FVector Center, Extent;
		Target->GetActorBounds(true, Center, Extent);
		Anchor = Center + FVector(0.f, 0.f, Extent.Z + 18.f);
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDLootPromptVisibility), false, Character);
	Params.AddIgnoredActor(Target);
	FVector2D ScreenPosition, Position;
	if (GetWorld()->LineTraceTestByChannel(Player->PlayerCameraManager->GetCameraLocation(), Anchor, ECC_Visibility, Params)
		|| !Player->ProjectWorldLocationToScreen(Anchor, ScreenPosition))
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
	// HUD는 로컬 플레이어 화면을 채운다. 현재 프레임의 영역으로 직접 변환해 DPI·HUD 배율과
	// 플레이어별 화면 원점을 반영하고, 이전 프레임 Slate 호스트 좌표에 의존하지 않는다.
	Position = (ScreenPosition - ViewportSize * FVector2D(LocalPlayer->Origin)) / PlayerSize * Size;
	if (Position.X < 0.f || Position.Y < 0.f || Position.X >= Size.X || Position.Y >= Size.Y)
	{
		HideLootPrompt();
		return;
	}
	LootPromptTarget = Target;
	LootPrompt->SetName(Name);
	LootPrompt->SetPrompt(Action, true);
	LootPrompt->SetVisibility(ESlateVisibility::HitTestInvisible);
	LootPrompt->ForceLayoutPrepass();
	const FVector2D CardSize = LootPrompt->GetDesiredSize();
	// 화면 가장자리에서도 카드 전체를 읽을 수 있게 안쪽으로 옮긴다.
	Position.X = FMath::Clamp(Position.X, FMath::Min(CardSize.X * .5f + 8.f, Size.X * .5f), FMath::Max(Size.X - CardSize.X * .5f - 8.f, Size.X * .5f));
	Position.Y = FMath::Clamp(Position.Y, FMath::Min(CardSize.Y + 8.f, Size.Y), FMath::Max(Size.Y - 8.f, CardSize.Y + 8.f));
	if (auto* PromptSlot = Cast<UCanvasPanelSlot>(LootPrompt->Slot)) PromptSlot->SetPosition(Position);
}
