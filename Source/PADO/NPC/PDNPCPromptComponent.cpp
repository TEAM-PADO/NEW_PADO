// Copyright PADO. All Rights Reserved.

#include "NPC/PDNPCPromptComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Character/PDCharacterBase.h"
#include "Components/WidgetComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/PDInventoryComponent.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "UI/NPC/PDServiceNPCUIUtils.h"
#include "PADO/Interaction/Component/PDInteractionComponent.h"
#include "UI/NPC/Widget/PDInteractionPromptWidget.h"
#include "UI/PDUISettings.h"
#include "UI/PDUISubsystem.h"

namespace PDNPCPrompt
{
	/** 이름표는 아래쪽 가운데, 행동 카드는 가운데를 기준점으로 둔다. */
	const FVector2D NamePivot(0.5f, 1.f);
	const FVector2D ActionPivot(0.5f, 0.5f);
	const FVector2D DrawSize(600.f, 180.f);
}

UPDNPCPromptComponent::UPDNPCPromptComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UPDNPCPromptComponent::BeginPlay()
{
	Super::BeginPlay();
	// Menu stations author their own screen hotspots and do not show proximity cards.
	if (GetOwner() && GetOwner()->ActorHasTag(TEXT("PD.Station.MenuService")))
	{
		SetComponentTickEnabled(false);
		return;
	}
	// 안내는 화면에만 쓰므로 화면이 없는 서버에서는 만들지 않는다.
	if (GetNetMode() == NM_DedicatedServer || !GetOwner() || !GetOwner()->GetRootComponent())
	{
		SetComponentTickEnabled(false);
		return;
	}
	SetComponentTickInterval(UpdateInterval);
	NameCard = CreateCard(TEXT("PromptName"), PDNPCPrompt::NamePivot, NameHeight);
	ActionCard = CreateCard(TEXT("PromptAction"), PDNPCPrompt::ActionPivot, ActionHeight);
	if (UPDInteractionPromptWidget* Card = NameCard ? Cast<UPDInteractionPromptWidget>(NameCard->GetUserWidgetObject()) : nullptr)
	{
		Card->SetName(ResolveName());
		Card->SetPrompt(FText::GetEmpty(), false);
	}
	if (UPDInteractionPromptWidget* Card = ActionCard ? Cast<UPDInteractionPromptWidget>(ActionCard->GetUserWidgetObject()) : nullptr)
	{
		Card->SetName(FText::GetEmpty());
		Card->SetPrompt(ResolveAction(), false);
	}
}

UWidgetComponent* UPDNPCPromptComponent::CreateCard(const TCHAR* Name, const FVector2D& Pivot, float Height)
{
	UWidgetComponent* Card = NewObject<UWidgetComponent>(GetOwner(), Name);
	Card->SetupAttachment(GetOwner()->GetRootComponent());
	Card->SetRelativeLocation(FVector(0.f, 0.f, Height));
	Card->SetWidgetSpace(EWidgetSpace::Screen);
	Card->SetWidgetClass(UPDInteractionPromptWidget::StaticClass());
	Card->SetDrawAtDesiredSize(true);
	Card->SetDrawSize(PDNPCPrompt::DrawSize);
	Card->SetPivot(Pivot);
	Card->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Card->SetWindowFocusable(false);
	Card->SetVisibility(false);
	Card->RegisterComponent();
	Card->InitWidget();
	if (UUserWidget* Widget = Card->GetUserWidgetObject())
	{
		// 문구를 넣기 전에 위젯 트리를 만든다.
		Widget->TakeWidget();
	}
	return Card;
}

void UPDNPCPromptComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	APlayerController* Player = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!NameCard || !ActionCard || !Player || !Player->IsLocalController() || !Player->PlayerCameraManager)
	{
		HideCards();
		return;
	}

	const bool bTarget = IsInteractionTarget(Player);
	const ULocalPlayer* LocalPlayer = Player->GetLocalPlayer();
	const UPDUISubsystem* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UPDUISubsystem>() : nullptr;
	const bool bWindowOpen = UI && UI->IsWindowOpen();

	// 행동 카드는 카메라 오른쪽으로 비켜 두어 몸을 가리지 않게 한다.
	const FVector Side = Player->PlayerCameraManager->GetCameraRotation().RotateVector(FVector::RightVector).GetSafeNormal2D() * ActionSideOffset;
	ActionCard->SetWorldLocation(GetOwner()->GetActorLocation() + FVector(0.f, 0.f, ActionHeight) + Side);

	const APawn* Viewer = Player->GetPawn();
	const float Distance = Viewer ? FVector::Dist(Viewer->GetActorLocation(), GetOwner()->GetActorLocation()) : TNumericLimits<float>::Max();
	const bool bNameVisible = ShouldShowName(Distance, GetDefault<UPDUISettings>()->NPCNameTagDistance, bWindowOpen,
		IsAnchorVisible(Player, NameCard->GetComponentLocation()));
	const bool bActionVisible = ShouldShow(bTarget, bWindowOpen, IsAnchorVisible(Player, ActionCard->GetComponentLocation()));
	NameCard->SetVisibility(bNameVisible);
	ActionCard->SetVisibility(bActionVisible);
	if (bNameVisible)
	{
		RefreshQuestMarker(Player);
	}
	if (UPDInteractionPromptWidget* Card = Cast<UPDInteractionPromptWidget>(ActionCard->GetUserWidgetObject()))
	{
		if (bActionVisible) Card->RefreshInteractionKey(LocalPlayer);
		// 출격 준비 중에도 대화는 열린다. 서비스를 못 쓰는 이유는 대화 창이 보인다.
		Card->SetPrompt(ResolveAction(), bActionVisible);
	}
}

bool UPDNPCPromptComponent::IsInteractionTarget(const APlayerController* Player) const
{
	const APDCharacterBase* Character = Cast<APDCharacterBase>(Player->GetPawn());
	const UPDInteractionComponent* Interaction = Character ? Character->GetInteractionComponent() : nullptr;
	AActor* Target = nullptr;
	UPrimitiveComponent* Aimed = nullptr;
	return Interaction && Interaction->FindInteractionTarget(Target, Aimed) && Target == GetOwner();
}

bool UPDNPCPromptComponent::IsAnchorVisible(const APlayerController* Player, const FVector& Anchor) const
{
	FVector2D ScreenPosition;
	int32 Width = 0;
	int32 Height = 0;
	Player->GetViewportSize(Width, Height);
	if (!Player->ProjectWorldLocationToScreen(Anchor, ScreenPosition, true)
		|| ScreenPosition.X < 0.f || ScreenPosition.Y < 0.f || ScreenPosition.X >= Width || ScreenPosition.Y >= Height)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDNPCPromptVisibility), false);
	Params.AddIgnoredActor(GetOwner());
	Params.AddIgnoredActor(Player->GetPawn());
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByChannel(Hit, Player->PlayerCameraManager->GetCameraLocation(), Anchor, ECC_Visibility, Params);
}

void UPDNPCPromptComponent::RefreshQuestMarker(const APlayerController* Player)
{
	UPDInteractionPromptWidget* Card = NameCard ? Cast<UPDInteractionPromptWidget>(NameCard->GetUserWidgetObject()) : nullptr;
	const APDServiceNPC* NPC = Cast<APDServiceNPC>(GetOwner());
	if (!Card || !NPC)
	{
		return;
	}
	// 의뢰 진행은 내 서비스 컴포넌트(본인에게만 복제), 제출 가능 여부는 내 인벤토리 보유 수로 정한다.
	const UPDServiceComponent* Service = Player ? Player->FindComponentByClass<UPDServiceComponent>() : nullptr;
	const UPDInventoryComponent* Inventory = Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	const int64 ProgressRevision = Service ? Service->GetRuntimeState().Revision : INDEX_NONE;
	const int64 InventoryRevision = Inventory ? Inventory->GetRevision() : INDEX_NONE;
	if (bMarkerKnown && ProgressRevision == MarkerProgressRevision && InventoryRevision == MarkerInventoryRevision)
	{
		return;
	}
	bMarkerKnown = true;
	MarkerProgressRevision = ProgressRevision;
	MarkerInventoryRevision = InventoryRevision;
	const EPDQuestMarker Marker = Service ? PDServiceNPCUI::GetQuestMarker(NPC->GetData(), *Service) : EPDQuestMarker::None;
	Card->SetMarker(Marker == EPDQuestMarker::Ready ? UPDInteractionPromptWidget::Text(TEXT("Quest.Marker.Ready"))
		: Marker == EPDQuestMarker::Available ? UPDInteractionPromptWidget::Text(TEXT("Quest.Marker.Available")) : FText::GetEmpty());
}

FText UPDNPCPromptComponent::ResolveName() const
{
	if (!DisplayName.IsEmpty())
	{
		return DisplayName;
	}
	return NameKey.IsEmpty() ? FText::GetEmpty() : UPDInteractionPromptWidget::Text(*NameKey);
}

FText UPDNPCPromptComponent::ResolveAction() const
{
	if (!ActionText.IsEmpty())
	{
		return ActionText;
	}
	return UPDInteractionPromptWidget::Text(ActionKey.IsEmpty() ? TEXT("Prompt.Talk") : *ActionKey);
}

void UPDNPCPromptComponent::HideCards()
{
	if (NameCard)
	{
		NameCard->SetVisibility(false);
	}
	if (ActionCard)
	{
		ActionCard->SetVisibility(false);
	}
}

bool UPDNPCPromptComponent::IsPromptVisible() const
{
	const UPDInteractionPromptWidget* Card = ActionCard ? Cast<UPDInteractionPromptWidget>(ActionCard->GetUserWidgetObject()) : nullptr;
	return ActionCard && ActionCard->IsVisible() && Card && Card->IsPromptVisible();
}
