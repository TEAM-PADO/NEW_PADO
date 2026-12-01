#include "Core/Raid/PDCaveChargePoint.h"

#include "Character/PDCharacterBase.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Interaction/Component/PDInteractionComponent.h"
#include "Inventory/PDInventoryComponent.h"
#include "Net/UnrealNetwork.h"
#include "NPC/Service/PDServiceComponent.h"

namespace
{
	const FName Carcass(TEXT("Region_Next"));

	FGameplayTag ChargeItem()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Quest.TNT"), false);
	}

	bool CanCredit(const FPDRaidParticipant& Participant)
	{
		return !Participant.bLeaving && (Participant.State == EPDRaidParticipantState::Active
			|| Participant.State == EPDRaidParticipantState::Extracting);
	}
}

const FName APDCaveChargePoint::QuestId(TEXT("Quest_CarcassCaveEntry"));

APDCaveChargePoint::APDCaveChargePoint()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	SetRootComponent(InteractionBox);
	InteractionBox->SetBoxExtent(FVector(27, 27, 38));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionObjectType(ECC_WorldDynamic);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Overlap);
	InteractionBox->SetGenerateOverlapEvents(false);

	InstalledChargeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("InstalledChargeMesh"));
	InstalledChargeMesh->SetupAttachment(InteractionBox);
	InstalledChargeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InstalledChargeMesh->SetGenerateOverlapEvents(false);
	InstalledChargeMesh->SetCanEverAffectNavigation(false);
	InstalledChargeMesh->SetVisibility(false);
}

void APDCaveChargePoint::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDCaveChargePoint, bInstalled);
}

void APDCaveChargePoint::OnRep_Installed()
{
	InstalledChargeMesh->SetVisibility(bInstalled);
}

bool APDCaveChargePoint::HasPendingQuest(const APlayerState* Player)
{
	const auto* Service = UPDServiceComponent::Find(Player);
	return Service && Service->IsQuestInProgress(QuestId);
}

bool APDCaveChargePoint::HasChargeItem(const APlayerState* Player)
{
	const auto* Inventory = Player ? Player->FindComponentByClass<UPDInventoryComponent>() : nullptr;
	return Inventory && Inventory->CountByItemId(ChargeItem()) > 0;
}

bool APDCaveChargePoint::ShouldShowOnMap(const APlayerState* Player) const
{
	const auto* Service = UPDServiceComponent::Find(Player);
	if (!Service || TargetId.IsNone()) return false;
	const auto& Progress = Service->GetRuntimeState();
	return bInstalled ? Progress.AcceptedQuests.Contains(QuestId) && !Progress.CompletedQuests.Contains(QuestId)
		: Service->IsQuestInProgress(QuestId);
}

bool APDCaveChargePoint::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	const APDCharacterBase* Pawn = Context.Instigator.Get();
	const auto* PlayerState = Pawn ? Pawn->GetPlayerState() : nullptr;
	const auto* Interaction = Pawn ? Pawn->GetInteractionComponent() : nullptr;
	return !bInstalled && !TargetId.IsNone() && Pawn && Pawn->IsPlayerControlled() && Pawn->GetWorld() == GetWorld()
		&& HasPendingQuest(PlayerState) && HasChargeItem(PlayerState)
		&& (!Context.AimedComponent || Context.AimedComponent == InteractionBox)
		&& Interaction && Interaction->CanReachTargetComponent(InteractionBox, GetActorLocation());
}

bool APDCaveChargePoint::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	if (!HasAuthority() || !CanInteract_Implementation(Context))
		return false;

	const auto* Mode = GetWorld()->GetAuthGameMode<APDRaidGameMode>();
	const auto* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	FGuid RaidId;
	int32 StartingPlayers = 0;
	if (!Mode || Mode->GetQuestRegionId() != Carcass || !Raid || Raid->IsRaidClosing()
		|| !Raid->TryGetRaidStartInfo(RaidId, StartingPlayers))
		return false;

	const auto* PlayerState = Context.Instigator->GetPlayerState();
	const auto* Participant = Raid->FindRaidParticipant(PlayerState);
	const auto* Installer = UPDServiceComponent::Find(PlayerState);
	const auto* Targets = Installer ? Installer->GetQuestTargets() : nullptr;
	const auto* Target = Targets ? Targets->FindRow<FPDQuestTargetData>(TargetId, TEXT("Cave charge")) : nullptr;
	if (!Participant || !CanCredit(*Participant) || !Target || Target->Type != EPDQuestObjectiveType::Interact
		|| Target->RegionId != Carcass || Installer->GetRuntimeState().QuestRaidId != RaidId
		|| Installer->GetRuntimeState().ResolvedQuestRaidId == RaidId)
		return false;

	auto* Inventory = PlayerState->FindComponentByClass<UPDInventoryComponent>();
	// Reserve the point before inventory delegates observe the consumption.
	bInstalled = true;
	if (Inventory->ServerConsumeByItemId(ChargeItem(), 1) != EPDItemContainerResult::Success)
	{
		bInstalled = false;
		return false;
	}
	OnRep_Installed();
	for (const auto& Member : Raid->GetRaidParticipants())
	{
		if (!CanCredit(Member)) continue;
		auto* Service = UPDServiceComponent::Find(Member.PlayerState);
		if (Service && Service->IsQuestInProgress(QuestId))
			Service->RecordQuestInteraction(TargetId, RaidId);
	}
	ForceNetUpdate();
	return true;
}
