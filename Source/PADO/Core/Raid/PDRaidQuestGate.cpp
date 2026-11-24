#include "Core/Raid/PDRaidQuestGate.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/World.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Net/UnrealNetwork.h"

APDRaidQuestGate::APDRaidQuestGate()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	FirstEntrance = CreateDefaultSubobject<USceneComponent>(TEXT("FirstEntrance"));
	SecondEntrance = CreateDefaultSubobject<USceneComponent>(TEXT("SecondEntrance"));
	FirstBlocker = CreateDefaultSubobject<UBoxComponent>(TEXT("FirstBlocker"));
	SecondBlocker = CreateDefaultSubobject<UBoxComponent>(TEXT("SecondBlocker"));

	FirstEntrance->SetupAttachment(GetRootComponent());
	SecondEntrance->SetupAttachment(GetRootComponent());
	FirstBlocker->SetupAttachment(FirstEntrance);
	SecondBlocker->SetupAttachment(SecondEntrance);
	FirstRockWall = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FirstRockWall"));
	SecondRockWall = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SecondRockWall"));
	FirstRockWall->SetupAttachment(FirstEntrance);
	SecondRockWall->SetupAttachment(SecondEntrance);
	FirstRockWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SecondRockWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	for (UBoxComponent* Blocker : { FirstBlocker.Get(), SecondBlocker.Get() })
	{
		Blocker->SetCollisionProfileName(TEXT("BlockAll"));
		Blocker->SetGenerateOverlapEvents(false);
	}
}

void APDRaidQuestGate::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APDRaidQuestGate, GateState);
}

void APDRaidQuestGate::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority() && RequiredQuestId.IsNone())
	{
		GateState.Phase = EPDRaidQuestGatePhase::Open;
	}
	ApplyGateState();
	if (HasAuthority() && !RequiredQuestId.IsNone())
	{
		GetWorldTimerManager().SetTimer(PollTimer, this, &ThisClass::EvaluateParty, 0.25f, true);
	}
}

void APDRaidQuestGate::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(PollTimer);
	GetWorldTimerManager().ClearTimer(OpeningTimer);
	Super::EndPlay(EndPlayReason);
}

void APDRaidQuestGate::EvaluateParty()
{
	const APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	FGuid RaidId;
	int32 StartingPlayerCount = 0;
	if (!Raid || !Raid->TryGetRaidStartInfo(RaidId, StartingPlayerCount))
	{
		return;
	}

	int32 CompletedPlayers = 0;
	for (const FPDRaidParticipant& Participant : Raid->GetRaidParticipants())
	{
		if (Participant.bLeaving || (Participant.State != EPDRaidParticipantState::Active
			&& Participant.State != EPDRaidParticipantState::Extracting))
		{
			continue;
		}
		const UPDServiceComponent* Service = UPDServiceComponent::Find(Participant.PlayerState);
		if (!Service)
		{
			return;
		}
		const FPDServiceRuntimeState& Progress = Service->GetRuntimeState();
		if (!Progress.GoalCompletedQuests.Contains(RequiredQuestId)
			&& !Progress.CompletedQuests.Contains(RequiredQuestId))
		{
			return;
		}
		++CompletedPlayers;
	}
	if (StartingPlayerCount <= 0 || CompletedPlayers != StartingPlayerCount)
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(PollTimer);
	GateState.StartServerTime = Raid->GetServerWorldTimeSeconds();
	if (OpenDelay <= 0.0f)
	{
		FinishOpening();
		return;
	}

	GateState.Phase = EPDRaidQuestGatePhase::Opening;
	ApplyGateState();
	ForceNetUpdate();
	GetWorldTimerManager().SetTimer(OpeningTimer, this, &ThisClass::FinishOpening, OpenDelay, false);
}

void APDRaidQuestGate::FinishOpening()
{
	GateState.Phase = EPDRaidQuestGatePhase::Open;
	ApplyGateState();
	ForceNetUpdate();
}

void APDRaidQuestGate::ApplyGateState()
{
	if (!HasActorBegunPlay() && !IsActorBeginningPlay())
	{
		return;
	}

	const bool bClosed = GateState.Phase != EPDRaidQuestGatePhase::Open;
	for (USceneComponent* Entrance : { FirstEntrance.Get(), SecondEntrance.Get() })
	{
		Entrance->SetVisibility(bClosed, true);
		TArray<USceneComponent*> AttachedComponents;
		Entrance->GetChildrenComponents(true, AttachedComponents);
		for (USceneComponent* Child : AttachedComponents)
		{
			if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Child))
			{
				Primitive->SetCollisionEnabled(
					bClosed && (Primitive == FirstBlocker.Get() || Primitive == SecondBlocker.Get())
					? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
			}
		}
	}
	OnGateStateChanged(GateState);
}
