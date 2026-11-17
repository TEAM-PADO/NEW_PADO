#include "NPC/Service/PDQuestVisitPoint.h"
#include "NPC/Service/PDServiceComponent.h"
#include "Components/BoxComponent.h"
#include "Core/Raid/PDRaidGameState.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"

APDQuestVisitPoint::APDQuestVisitPoint()
{
	VisitBox=CreateDefaultSubobject<UBoxComponent>(TEXT("VisitBox"));SetRootComponent(VisitBox);
	VisitBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	VisitBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	VisitBox->SetCollisionResponseToChannel(ECC_Pawn,ECR_Overlap);
	VisitBox->SetGenerateOverlapEvents(true);
}
void APDQuestVisitPoint::BeginPlay()
{
	Super::BeginPlay();
	if(HasAuthority()) VisitBox->OnComponentBeginOverlap.AddUniqueDynamic(this,&ThisClass::HandleEnter);
}
void APDQuestVisitPoint::RefreshPresentPlayers()
{
	if(!HasAuthority()) return;
	TArray<AActor*> Players;VisitBox->GetOverlappingActors(Players,APawn::StaticClass());
	for(auto* Player:Players) HandleEnter(nullptr,Player,nullptr,0,false,FHitResult());
}
void APDQuestVisitPoint::HandleEnter(UPrimitiveComponent*,AActor* Other,UPrimitiveComponent*,int32,bool,const FHitResult&)
{
	if(!HasAuthority() || TargetId.IsNone()) return;
	const auto* Pawn=Cast<APawn>(Other);
	const auto* State=GetWorld()->GetGameState<APDRaidGameState>();
	auto* Player=Pawn ? Pawn->GetPlayerState() : nullptr;
	const auto* Participant=State ? State->FindRaidParticipant(Player) : nullptr;
	if(!Participant || (Participant->State!=EPDRaidParticipantState::Active && Participant->State!=EPDRaidParticipantState::Extracting)) return;
	FGuid RaidId;int32 Players=0;
	if(State->TryGetRaidStartInfo(RaidId,Players))
		if(auto* Service=UPDServiceComponent::Find(Player)) Service->RecordQuestVisit(TargetId,RaidId);
}
