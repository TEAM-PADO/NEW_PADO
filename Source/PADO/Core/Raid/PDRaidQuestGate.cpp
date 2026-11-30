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
		if (auto* Raid = GetWorld()->GetGameState<APDRaidGameState>())
		{
			Raid->OnRaidStarted().AddUObject(this, &ThisClass::EvaluateParty);
			FGuid RaidId;
			int32 StartingPlayerCount = 0;
			if (Raid->TryGetRaidStartInfo(RaidId, StartingPlayerCount))
				EvaluateParty(RaidId, StartingPlayerCount);
		}
	}
}

void APDRaidQuestGate::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (auto* Raid = GetWorld()->GetGameState<APDRaidGameState>())
		Raid->OnRaidStarted().RemoveAll(this);
	GetWorldTimerManager().ClearTimer(OpeningTimer);
	Super::EndPlay(EndPlayReason);
}

void APDRaidQuestGate::EvaluateParty(const FGuid& RaidId, int32 StartingPlayerCount)
{
	const APDRaidGameState* Raid = GetWorld()->GetGameState<APDRaidGameState>();
	if (bEvaluatedAtRaidStart || !Raid || Raid->GetRaidId() != RaidId)
		return;
	bEvaluatedAtRaidStart = true;
	const auto& Participants = Raid->GetRaidParticipants();
	if (StartingPlayerCount <= 0 || Participants.Num() != StartingPlayerCount)
		return;
	bool bHasAcceptedQuest = false;
	for (const auto& Participant : Participants)
	{
		const UPDServiceComponent* Service = UPDServiceComponent::Find(Participant.PlayerState);
		if (Participant.bLeaving || Participant.State != EPDRaidParticipantState::Active || !Service)
			return;
		const auto& Progress = Service->GetRuntimeState();
		if (Progress.AcceptedQuests.Contains(RequiredQuestId))
			bHasAcceptedQuest = true;
		else if (!Progress.CompletedQuests.Contains(RequiredQuestId))
			return;
	}
	if (!bHasAcceptedQuest)
		return;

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
	static const FName RockCollisionTag(TEXT("EntranceRockCollision"));
	SetActorEnableCollision(bClosed);
	for (USceneComponent* Entrance : { FirstEntrance.Get(), SecondEntrance.Get() })
	{
		Entrance->SetVisibility(bClosed, true);
		TArray<USceneComponent*> AttachedComponents;
		Entrance->GetChildrenComponents(true, AttachedComponents);
		for (USceneComponent* Child : AttachedComponents)
		{
			if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Child))
			{
				const bool bBlocker = Primitive == FirstBlocker.Get() || Primitive == SecondBlocker.Get();
				const bool bRockSurface = Primitive->ComponentHasTag(RockCollisionTag);
				Primitive->SetCollisionEnabled(bClosed && (bBlocker || bRockSurface)
					? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
			}
		}
	}
	OnGateStateChanged(GateState);
}
