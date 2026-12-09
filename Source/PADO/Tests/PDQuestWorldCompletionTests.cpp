#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDTestWorldUtils.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AI/Boss/Hunter/PDHunter.h"
#include "AI/Boss/PDBossArena.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Character/PDHealthComponent.h"
#include "Character/PDPlayerController.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Core/Raid/PDRaidQuestGate.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Profile/PDProfileSaveGame.h"
#include "NPC/PDServiceNPC.h"
#include "NPC/Service/PDServiceComponent.h"
#include "NPC/Service/PDQuestVisitPoint.h"
#include "NPC/Service/Struct/PDServiceQuestData.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/Level.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDQuestWorldCompletionTest, "PADO.NPC.Service.WorldCompletion",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Read shipped map actors/tables, then exercise real capsule overlaps and lethal GAS damage.
// No objective events are injected: this catches mismatched placed Blueprint classes as well.
bool FPDQuestWorldCompletionTest::RunTest(const FString&)
{
 auto* Quests=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_ServiceQuests.DT_ServiceQuests"));
 auto* Targets=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_QuestTargets.DT_QuestTargets"));
 auto* NPCs=LoadObject<UDataTable>(nullptr,TEXT("/Game/PADO/NPC/DT_NPCs.DT_NPCs"));
 const TCHAR* PropsPath=TEXT("/Game/PADO/Levels/L_RaidVastatia_ETC.L_RaidVastatia_ETC");
 const bool bPropsWasLoaded=FindObject<UWorld>(nullptr,PropsPath)!=nullptr;
 auto* Props=LoadObject<UWorld>(nullptr,PropsPath);
 // Map packages initialize world subsystems even without a play session. Own their cleanup.
 ON_SCOPE_EXIT
 {
  if(Props && !bPropsWasLoaded)Props->CleanupWorld();
 };
 if(!TestTrue(TEXT("Production quest tables and the authored map package load"),Quests && Targets && NPCs && Props)) return false;
 APDHunter* PlacedHunter=nullptr;
 for(AActor* Actor:Props->PersistentLevel->Actors)
 {
  if(auto* Hunter=Cast<APDHunter>(Actor))PlacedHunter=Hunter;
 }
 // 2026-12-03: the Ferris wheel and alternate-exit side quests were removed; only the main overlook is checked here.
 // 2026-12-04: the park survey was removed too; no quest visits the overlook, so its room/floor and arena-distance checks went with it.
 if(!TestNotNull(TEXT("The actual placed hunter exists"),PlacedHunter)) return false;
 const auto* HunterTarget=Targets->FindRow<FPDQuestTargetData>(TEXT("Hunter"),TEXT("World completion"));
 UClass* OldHunter=LoadClass<APDHunter>(nullptr,TEXT("/Game/PADO/AI/BluePrints/Hunter/BP_PDHunter.BP_PDHunter_C"));
 if(!TestNotNull(TEXT("Hunter registry"),HunterTarget))return false;
 TestTrue(TEXT("Reproduction: actual BP70 is not derived from the old quest Blueprint"),OldHunter && !PlacedHunter->GetClass()->IsChildOf(OldHunter));
 TestTrue(TEXT("Fixed target matches the actual map hunter"),PlacedHunter->IsA(HunterTarget->ActorClass.LoadSynchronous()));

 FWorldContext* Context=nullptr;UWorld* World=PDTestWorldUtils::CreateInitializedTestWorld(Context);
 if(!TestNotNull(TEXT("Authority gameplay world"),World))return false;
 ON_SCOPE_EXIT {PDTestWorldUtils::DestroyTestWorld(World);};
 auto* Mode=World->SpawnActor<APDRaidGameMode>();
 FindFProperty<FObjectProperty>(UWorld::StaticClass(),TEXT("AuthorityGameMode"))->SetObjectPropertyValue_InContainer(World,Mode);
 Mode->RaidRegionId=TEXT("RuinedCity");
 auto* Raid=World->SpawnActor<APDRaidGameState>();auto* Station=World->SpawnActor<APDStationGameState>();
 auto* StationState=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
 TArray<APDPlayerController*> Controllers;TArray<ATPSCharacterBase*> Bodies;TArray<UPDServiceComponent*> Services;TArray<APlayerState*> Players;
 TArray<FPrimaryAssetId> ItemIds;UAssetManager::Get().GetPrimaryAssetIdList(UPDItemDefinition::PrimaryAssetType,ItemIds);
 TArray<UPDItemDefinition*> Definitions;
 for(const auto& Id:ItemIds)if(auto* D=Cast<UPDItemDefinition>(UAssetManager::Get().GetPrimaryAssetPath(Id).TryLoad()))Definitions.Add(D);
 auto* Catalog=NewObject<UPDItemCatalog>();FString Error;
 if(!TestTrue(TEXT("Actual reward catalog"),Catalog->Initialize(Definitions,Error)))return false;
 for(int32 Index=0;Index<4;++Index)
 {
  auto* PC=World->SpawnActor<APDPlayerController>();auto* Body=PDCharacterTestUtils::SpawnPlayerCharacter(World,FVector(100000+Index*1000,0,100));
  PC->PlayerState=Body->GetPlayerState();PC->PlayerState->SetOwner(PC);PC->Possess(Body);
  FindFProperty<FBoolProperty>(APDPlayerController::StaticClass(),TEXT("bSessionProfileReady"))->SetPropertyValue_InContainer(PC,true);
  auto* Bag=UPDInventoryComponent::FindForPawn(Body);Bag->SetCatalogOverride(Catalog);
  auto* BagState=FindFProperty<FStructProperty>(Bag->GetClass(),TEXT("State"))->ContainerPtrToValuePtr<FPDInventoryReplicatedState>(Bag);
  BagState->Container=FPDItemContainer(64,0.f);BagState->Stash=FPDItemContainer(128,0.f);
  auto* Service=PC->FindComponentByClass<UPDServiceComponent>();Service->ServiceQuests=Quests;Service->QuestTargets=Targets;
  Service->RuntimeState.CompletedQuests={TEXT("Quest_FirstReturn"),TEXT("Quest_FirstAmmo"),TEXT("Quest_PrivacyCurtain")};
  Service->RuntimeState.GoalCompletedQuests=Service->RuntimeState.CompletedQuests;
  Service->RefreshQuestGoals();
  StationState->Participants.AddDefaulted_GetRef().PlayerState=PC->PlayerState;
  Controllers.Add(PC);Bodies.Add(Body);Services.Add(Service);Players.Add(PC->PlayerState);
 }
 auto* Service=Services[0];int64 RequestId=1000;
 auto* NPC=World->SpawnActor<APDServiceNPC>(Bodies[0]->GetActorLocation()+FVector(100,0,0),FRotator::ZeroRotator);
 auto Send=[&](FName Id,EPDServiceType Type)
 {
  World->SetGameState(Station);
  auto* Definition=Quests->FindRow<FPDServiceQuestData>(Id,TEXT("World completion request"));
  NPC->SetActorLocation(Bodies[0]->GetActorLocation()+FVector(100,0,0));
  NPC->SetData(NPCs,Definition->NpcId);
  TestTrue(TEXT("Actual NPC service session opens"),Controllers[0]->GetInventoryCommandComponent()->ServerOpenService(NPC));
  FPDServiceRequest Request;Request.RequestId=++RequestId;Request.ViewRevision=Service->RuntimeState.Revision;
  Request.NpcId=Definition->NpcId;Request.DefinitionId=Id;Request.Service=Type;
  return Service->HandleRequest(Request);
 };
 if(!TestTrue(TEXT("NPC accepts Quest_FirstCore"),Send(TEXT("Quest_FirstCore"),EPDServiceType::QuestAccept).IsSuccess()))return false;
 World->SetGameState(Raid);Raid->InitializeRaidParticipants({Players[0],Players[1],Players[2]});
 const FGuid RaidId=FGuid::NewGuid();Raid->SetRaidStartPending(RaidId,false);
 TestTrue(TEXT("Actual raid start confirmed"),Raid->ConfirmRaidStart(RaidId,3));
 for(auto* S:Services)S->BeginQuestRaid(RaidId);
 // Use the engine's normal actor BeginPlay pass without starting map travel.
 World->GetWorldSettings()->NotifyBeginPlay();
 auto Move=[&](const FVector& Position)
 {
  Bodies[0]->SetActorLocation(Position,false,nullptr,ETeleportType::TeleportPhysics);
  Bodies[0]->GetCapsuleComponent()->UpdateOverlaps();
 };
 // 2026-12-04: the overlook visit/extract steps left with the park survey; the next main request is the four-fragment delivery.
 auto* Bag=UPDInventoryComponent::FindForPawn(Bodies[0]);
 const FGameplayTag Fragment=FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Material.CoreFragment"));
 const FGameplayTag LesserCore=FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Core.Lesser"));
 TestTrue(TEXT("First core is not reported without fragments"),!Send(TEXT("Quest_FirstCore"),EPDServiceType::QuestSubmit).IsSuccess());
 TestTrue(TEXT("The first core request leaves Hunter unavailable before the report"),
  Send(TEXT("Quest_Boss_CityHall"),EPDServiceType::QuestAccept).Code==EPDServiceResultCode::PrerequisiteMissing);
 TestTrue(TEXT("Four recovered fragments go into the bag"),Bag->ServerCreateItem(Fragment,4)==EPDItemContainerResult::Success);
 const int32 CoresBeforeReport=Bag->CountIncludingStash(LesserCore);
 TestTrue(TEXT("Actual first core report is accepted"),Send(TEXT("Quest_FirstCore"),EPDServiceType::QuestSubmit).IsSuccess());
 TestEqual(TEXT("First core report consumes the fragments"),Bag->CountIncludingStash(Fragment),0);
 TestEqual(TEXT("First core report grants one core once"),Bag->CountIncludingStash(LesserCore),CoresBeforeReport+1);
 TestTrue(TEXT("Repeated first core report is rejected"),Send(TEXT("Quest_FirstCore"),EPDServiceType::QuestSubmit).Code==EPDServiceResultCode::AlreadyCompleted);
 TestEqual(TEXT("Repeated first core report grants no extra core"),Bag->CountIncludingStash(LesserCore),CoresBeforeReport+1);
 TestFalse(TEXT("First core report offers Hunter without accepting it"),Service->RuntimeState.AcceptedQuests.Contains(TEXT("Quest_Boss_CityHall")));
 TestTrue(TEXT("Elio accepts the explicit Hunter request after the report"),Send(TEXT("Quest_Boss_CityHall"),EPDServiceType::QuestAccept).IsSuccess());
 World->SetGameState(Raid);
 for(int32 Index=1;Index<Services.Num();++Index)
 {Services[Index]->RuntimeState.AcceptedQuests.AddUnique(TEXT("Quest_Boss_CityHall"));}
 auto* Boss=World->SpawnActorDeferred<APDHunter>(PlacedHunter->GetClass(),FTransform(FVector(0,2000,100)),nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
 if(!TestNotNull(TEXT("Spawn actual placed hunter Blueprint"),Boss))return false;
 Boss->AutoPossessAI=EAutoPossessAI::Disabled;
 FindFProperty<FObjectProperty>(APDHunter::StaticClass(),TEXT("Park"))->SetObjectPropertyValue_InContainer(Boss,World->SpawnActor<APDBossArena>());
 Boss->FinishSpawning(FTransform(FVector(0,2000,100)));
 TestTrue(TEXT("Hunter initialized for the confirmed raid"),Boss->InitializeForRaid(3));
 TestTrue(TEXT("Hunter is engaged"),Boss->SetEncounterPhase(EPDBossEncounterPhase::Engaged));
 TestTrue(TEXT("First player deals actual GAS damage"),UPDGE_Damage::ApplyDamage(*Bodies[0]->GetPDAbilitySystemComponent(),*Boss->GetPDAbilitySystemComponent(),100.f,Bodies[0]));
 TestFalse(TEXT("Damage without death does not finish hunter quest"),Service->AreQuestGoalsMet(TEXT("Quest_Boss_CityHall")));
 auto* TeammateHealth=Bodies[2]->GetHealthComponent();
 FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(),TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(TeammateHealth,true);
 UPDGE_Damage::ApplyDamage(*Bodies[0]->GetPDAbilitySystemComponent(),*Bodies[2]->GetPDAbilitySystemComponent(),100.f,nullptr);
 TestTrue(TEXT("The distant teammate is downed when the boss dies"),TeammateHealth->IsDowned());
 TestTrue(TEXT("Second player deals lethal actual GAS damage"),UPDGE_Damage::ApplyDamage(*Bodies[1]->GetPDAbilitySystemComponent(),*Boss->GetPDAbilitySystemComponent(),10000.f,Bodies[1]));
 TestTrue(TEXT("Actual BP70 health reaches dead state"),Boss->IsDead());
 PDTestWorldUtils::AdvanceTimers(*World,0.05f);
 TestTrue(TEXT("Real deferred boss death completes contributor's hunter quest"),Service->AreQuestGoalsMet(TEXT("Quest_Boss_CityHall")));
 TestTrue(TEXT("Lethal-hit contributor also receives the quest kill"),Services[1]->AreQuestGoalsMet(TEXT("Quest_Boss_CityHall")));
 TestEqual(TEXT("Downed teammate dealt no boss damage"),Boss->GetDamageContribution(Players[2]),0.f);
 TestTrue(TEXT("Downed teammate receives the shared boss quest kill at zero damage"),Services[2]->AreQuestGoalsMet(TEXT("Quest_Boss_CityHall")));
 TestFalse(TEXT("Player outside the raid roster receives no boss quest kill"),Services[3]->AreQuestGoalsMet(TEXT("Quest_Boss_CityHall")));
 TestTrue(TEXT("Actual boss death unlocks Carcass before claiming money"),Service->HasUnlockedRegion(TEXT("Region_Next")));
 PDTestWorldUtils::AdvanceTimers(*World,0.1f);
 const auto* SharedKill=Services[2]->RuntimeState.QuestHistory.FindByPredicate([](const auto& History)
  {return History.Type==EPDQuestObjectiveType::Kill && History.TargetId==TEXT("Hunter");});
 TestEqual(TEXT("The teammate records the boss death once"),SharedKill ? SharedKill->Count : 0,1);
 Service->ResolveQuestRaid(RaidId,true,TEXT("RuinedCity"));
 Move(FVector(100000,0,100));
 {
  const FName Id(TEXT("Quest_Boss_CityHall"));
  const int64 Money=Service->RuntimeState.Money;
  const int64 Reward=Quests->FindRow<FPDServiceQuestData>(Id,TEXT("Reward"))->RewardMoney;
  TestTrue(*FString::Printf(TEXT("Actual NPC submission completes %s"),*Id.ToString()),Send(Id,EPDServiceType::QuestSubmit).IsSuccess());
  TestTrue(TEXT("Submitted quest is completed"),Service->RuntimeState.CompletedQuests.Contains(Id));
  TestEqual(TEXT("Reward money is paid once"),Service->RuntimeState.Money,Money+Reward);
  TestTrue(TEXT("Duplicate reward submission is rejected"),Send(Id,EPDServiceType::QuestSubmit).Code==EPDServiceResultCode::AlreadyCompleted);
  TestEqual(TEXT("Duplicate submission cannot pay twice"),Service->RuntimeState.Money,Money+Reward);
 }
 auto* Save=NewObject<UPDProfileSaveGame>();Save->Profile.NPCProgress=Service->MakeProgressData();TArray<uint8> Bytes;
 TestTrue(TEXT("Completed real-world objectives serialize through Unreal SaveGame"),UGameplayStatics::SaveGameToMemory(Save,Bytes));
 auto* Loaded=Cast<UPDProfileSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
 TestTrue(TEXT("Quest completion and unlocks survive actual save serialization"),Loaded && Loaded->Profile.NPCProgress.CompletedQuests==Save->Profile.NPCProgress.CompletedQuests && Loaded->Profile.NPCProgress.UnlockedRegions==Save->Profile.NPCProgress.UnlockedRegions);

 UClass* CaveGateClass = LoadClass<APDRaidQuestGate>(nullptr,
  TEXT("/Game/PADO/JGE/Carcass/Blueprints/Environment/BP_Carcass_CaveQuestGate.BP_Carcass_CaveQuestGate_C"));
 if (!TestNotNull(TEXT("Carcass cave gate Blueprint"), CaveGateClass)) return false;
 const FName OctoQuest(TEXT("Quest_CarcassOcto"));
 Services[0]->RuntimeState.AcceptedQuests.Add(OctoQuest);
 Services[1]->RuntimeState.CompletedQuests.Add(OctoQuest);
 Services[3]->RuntimeState.AcceptedQuests.Add(OctoQuest);
 const auto CheckGate = [&](const TCHAR* Description, const TArray<APlayerState*>& Party, bool bShouldOpen)
 {
  APDRaidGameState* GateRaid = World->SpawnActor<APDRaidGameState>();
  if (!TestNotNull(TEXT("Cave party raid"), GateRaid)) return;
  World->SetGameState(GateRaid);
  GateRaid->InitializeRaidParticipants(Party);
  const FGuid GateRaidId = FGuid::NewGuid();
  GateRaid->SetRaidStartPending(GateRaidId, false);
  APDRaidQuestGate* Gate = World->SpawnActor<APDRaidQuestGate>(CaveGateClass);
  if (TestNotNull(TEXT("Cave gate"), Gate))
  {
   TestTrue(TEXT("Gate is closed before departure"), Gate->GetActorEnableCollision());
   TestTrue(TEXT("Confirm departure with the specified party"), GateRaid->ConfirmRaidStart(GateRaidId, Party.Num()));
   TestEqual(Description, !Gate->GetActorEnableCollision(), bShouldOpen);
   Gate->Destroy();
  }
  World->SetGameState(Station);
  GateRaid->Destroy();
 };
 CheckGate(TEXT("Solo quest holder can enter"), {Players[0]}, true);
 CheckGate(TEXT("Two quest holders can enter"), {Players[0], Players[3]}, true);
 CheckGate(TEXT("A player who reported Octo can accompany a quest holder"), {Players[1], Players[0]}, true);
 CheckGate(TEXT("An unqualified third member keeps both entrances closed"), {Players[0], Players[1], Players[2]}, false);
 CheckGate(TEXT("A completed player alone can re-enter to hunt Octo again"), {Players[1]}, true);
 CheckGate(TEXT("A player without the quest alone keeps the cave closed"), {Players[2]}, false);
 Services[3]->RuntimeState.AcceptedQuests.Remove(OctoQuest);
 Services[3]->RuntimeState.CompletedQuests.Add(OctoQuest);
 CheckGate(TEXT("An all-completed party can re-enter"), {Players[1], Players[3]}, true);
 return true;
}
#endif
