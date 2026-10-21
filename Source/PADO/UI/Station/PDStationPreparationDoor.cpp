#include "UI/Station/PDStationPreparationDoor.h"
#include "Character/PDCharacterBase.h"
#include "Character/PDPlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Station/PDStationGameState.h"
#include "Interaction/Component/PDInteractionComponent.h"
#include "NPC/PDNPCPromptComponent.h"
#include "UI/Station/ViewModel/PDStationViewModel.h"
#include "UObject/ConstructorHelpers.h"

APDStationPreparationDoor::APDStationPreparationDoor()
{
	bReplicates = true;
	DoorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DoorMesh"));
	SetRootComponent(DoorMesh);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Mesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Mesh.Succeeded()) DoorMesh->SetStaticMesh(Mesh.Object);
	DoorMesh->SetRelativeScale3D(FVector(4.f, .4f, 4.f));
	DoorMesh->SetCollisionProfileName(TEXT("BlockAll"));
	Prompt = CreateDefaultSubobject<UPDNPCPromptComponent>(TEXT("PreparationPrompt"));
	Prompt->DisplayName = NSLOCTEXT("PDStationPreparation", "DoorName", "출격문");
	Prompt->ActionText = NSLOCTEXT("PDStationPreparation", "DoorAction", "출격 준비");
	Prompt->NameHeight = 250.f; Prompt->ActionHeight = 40.f;
}

bool APDStationPreparationDoor::CanInteract_Implementation(const FPDInteractionContextStruct& Context) const
{
	const auto* Pawn = Context.Instigator.Get();
	const auto* Controller = Pawn ? Cast<APDPlayerController>(Pawn->GetController()) : nullptr;
	const auto* State = GetWorld() ? GetWorld()->GetGameState<APDStationGameState>() : nullptr;
	if (!Pawn || !Pawn->IsAlive() || !Controller || !State || State->GetStationSnapshot().Phase != EPDStationPhase::StationOpen) return false;
	const auto Snapshot = State->GetStationSnapshot();
	const auto* Member = Snapshot.Participants.FindByPredicate([Controller](const auto& Entry){return Entry.PlayerState == Controller->PlayerState;});
	const auto* Interaction = Pawn->GetInteractionComponent();
	return Member && !Member->bLeaving && Interaction && Interaction->CanReachTarget(this);
}

bool APDStationPreparationDoor::Interact_Implementation(const FPDInteractionContextStruct& Context)
{
	if (!HasAuthority() || !CanInteract_Implementation(Context)) return false;
	auto* Controller = Cast<APDPlayerController>(Context.Instigator->GetController());
	Controller->ClientOpenStationPreparation(this);
	return true;
}
