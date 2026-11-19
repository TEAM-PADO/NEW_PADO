// Copyright PADO. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "EngineUtils.h"
#include "Character/PDPlayerController.h"
#include "Core/Station/PDStationGameState.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Inventory/PDInventoryComponent.h"
#include "Inventory/PDInventoryCommandComponent.h"
#include "Inventory/Loot/PDLootContainerComponent.h"
#include "Inventory/Loot/PDLootBoxActor.h"
#include "Inventory/Stash/PDStashAccessComponent.h"
#include "Item/Catalog/PDItemCatalog.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "Item/Trait/PDItemContainerTrait.h"
#include "Item/Trait/PDItemEquipmentTrait.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/UnrealType.h"

namespace PDStationDiscardTests
{
 UE_DEFINE_GAMEPLAY_TAG_STATIC(MaterialId,"Test.StationDiscard.Material");
 UE_DEFINE_GAMEPLAY_TAG_STATIC(RareId,"Test.StationDiscard.Rare");
 UE_DEFINE_GAMEPLAY_TAG_STATIC(BagId,"Test.StationDiscard.Backpack");
 UE_DEFINE_GAMEPLAY_TAG_STATIC(VestId,"Test.StationDiscard.Vest");
 UE_DEFINE_GAMEPLAY_TAG_STATIC(HelmetId,"Test.StationDiscard.Helmet");

 UPDItemDefinition* Definition(FGameplayTag Id,int32 Stack=1,EPDEquipmentType Type=EPDEquipmentType::None,int32 Slots=0)
 {
  auto* D=NewObject<UPDItemDefinition>();D->ItemId=Id;D->MaxStackSize=Stack;D->Weight=.1f;
  D->Presentation.StaticMesh=NewObject<UStaticMesh>(D);D->Presentation.bSimulatePhysicsInWorld=false;
  if(Type!=EPDEquipmentType::None) {auto* E=NewObject<UPDItemEquipmentTrait>(D);E->SlotType=Type;D->Traits.Add(E);}
  if(Slots) {auto* C=NewObject<UPDItemContainerTrait>(D);C->SlotCapacity=Slots;C->AdditionalMaxWeight=100;D->Traits.Add(C);}
  return D;
 }
 FPDItemContainerEntry Entry(int32 Slot,FGameplayTag Id,int32 Count=1,int32 Ammo=0)
 {FPDItemContainerEntry E;E.SlotIndex=Slot;E.Item=FPDItemInstance::MakeNew(Id,Count);E.Item.LoadedAmmo=Ammo;return E;}

 struct FFixture
 {
  FWorldContext* Context=nullptr;
  UWorld* World=PDTestWorldUtils::CreateInitializedTestWorld(Context);
  ATPSCharacterBase* Body=PDCharacterTestUtils::SpawnPlayerCharacter(World);
  UPDInventoryComponent* Inventory=UPDInventoryComponent::FindForPawn(Body);
  APDPlayerController* Controller=World->SpawnActor<APDPlayerController>();
  APDStationGameState* Station=nullptr;
  UPDLootContainerComponent* Trash=nullptr;
  UPDInventoryCommandComponent* Commands=Controller->GetInventoryCommandComponent();
  UPDHeldItemComponent* Hand=Body->GetHeldItemComponent();
  UPDItemCatalog* Catalog=NewObject<UPDItemCatalog>();
  FPDPersonalItemSnapshot Seed;FString Error;int32 BagFirst=0,VestFirst=0;
  FFixture(bool bStation=true)
  {
   check(PDCharacterTestUtils::ConfigureHolderSocket(Body));
   Controller->PlayerState=Body->GetPlayerState();Controller->SetPawn(Body);Body->Controller=Controller;
   if(bStation)
   {
    Station=World->SpawnActor<APDStationGameState>();World->SetGameState(Station);SetCondition(TEXT("Available"));
    Trash=Station->GetStationTrash();Trash->SetCatalogOverride(Catalog);
   }
   else World->SetGameState(World->SpawnActor<APDRaidGameState>());
   auto* Rifle=Definition(TAG_PD_Item_Id_Weapon_AssaultRifle);
   auto* Magazine=NewObject<UPDItemMagazineTrait>(Rifle);Magazine->Capacity=12;Rifle->Traits.Add(Magazine);
   check(Catalog->Initialize({Definition(MaterialId,20),Definition(RareId),Rifle,
    Definition(BagId,1,EPDEquipmentType::Backpack,4),Definition(VestId,1,EPDEquipmentType::BodyArmor,3),
    Definition(HelmetId,1,EPDEquipmentType::Headwear)},Error));
   Inventory->SetCatalogOverride(Catalog);
   Seed.Equipment={Entry(0,Rifle->ItemId,1,7),Entry(1,Rifle->ItemId,1,3),Entry(2,HelmetId),Entry(3,VestId),Entry(4,BagId)};
   check(Inventory->ServerApplySnapshot(Seed,Error));
   BagFirst=Inventory->GetStorageFirstSlot(4);VestFirst=Inventory->GetStorageFirstSlot(3);
   Seed.Inventory={Entry(0,MaterialId,15),Entry(1,Rifle->ItemId,1,5),Entry(BagFirst,MaterialId,4),Entry(BagFirst+1,RareId),Entry(VestFirst,MaterialId,6)};
   Seed.Stash={Entry(0,MaterialId,13),Entry(1,Rifle->ItemId,1,9)};Seed.SafePocket={Entry(0,MaterialId,2)};
   check(Inventory->ServerApplySnapshot(Seed,Error));check(Inventory->ServerSelectEquipmentSlot(0));
   if(Station)check(Commands->ServerOpenStash(Station->FindComponentByClass<UPDStashAccessComponent>()));
  }
  ~FFixture(){PDTestWorldUtils::DestroyTestWorld(World);}
  void SetCondition(const FString& Condition)
  {
   if(!Station)return;
   auto* S=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(Station);
   S->Phase=Condition==TEXT("ExchangeBlocked")?EPDStationPhase::Closing:EPDStationPhase::StationOpen;
   S->Participants.Reset();auto& P=S->Participants.AddDefaulted_GetRef();P.PlayerState=Body->GetPlayerState();P.bReady=Condition==TEXT("Ready");
  }
  void FillTrash(int32 FreeSlots=0)
  {
   FPDItemContainer Plan=Trash->GetContainer();
   while(Plan.GetUsedSlotCount()<Plan.GetSlotCapacity()-FreeSlots)
    check(Plan.TryAddAll(FPDItemInstance::MakeNew(RareId,1),*Catalog)==EPDItemContainerResult::Success);
   Trash->ServerCommitContainer(MoveTemp(Plan));
  }
  int32 Owned(FGameplayTag Id) const
  {return Inventory->GetContainer().CountByItemId(Id)+Inventory->GetEquipment().CountByItemId(Id)+Inventory->GetStash().CountByItemId(Id)+Inventory->GetSafePocket().CountByItemId(Id);}
  TArray<APDWorldItemActor*> Ground() const
  {TArray<APDWorldItemActor*> R;for(TActorIterator<APDWorldItemActor> A(World);A;++A)if(!A->IsActorBeingDestroyed()&&A->GetItemState()==EPDWorldItemState::World)R.Add(*A);return R;}
  int32 GroundCount(FGameplayTag Id) const
  {int32 N=0;for(auto* A:Ground())if(A->GetItemInstance().ItemId==Id)N+=A->GetItemInstance().Quantity;return N;}
 };

 const TArray<FString> Routes={TEXT("PocketMaterial"),TEXT("BackpackCargo"),TEXT("VestCargo"),TEXT("StoredWeapon"),
  TEXT("EquippedHeldWeapon"),TEXT("EquippedOtherWeapon"),TEXT("Helmet"),TEXT("Backpack"),TEXT("Vest"),TEXT("StashMaterial"),TEXT("StashWeapon"),TEXT("HeldAction"),
  TEXT("ToTrashHeldWeapon"),TEXT("ToTrashOtherWeapon"),TEXT("ToTrashStoredWeapon"),TEXT("ToTrashMaterial"),TEXT("ToTrashHelmet"),TEXT("ToTrashBackpack"),TEXT("ToTrashVest"),TEXT("ToTrashBackpackEmpty"),TEXT("ToTrashVestEmpty")};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPDStationDiscardRoutesTest,"PADO.Inventory.StationDiscard.Routes",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
void FPDStationDiscardRoutesTest::GetTests(TArray<FString>& Names,TArray<FString>& Commands) const
{
 using namespace PDStationDiscardTests;
 for(const FString& Route:Routes)
  for(const TCHAR* Condition:{TEXT("Available"),TEXT("TrashFull"),TEXT("Stale"),TEXT("ExchangeBlocked"),TEXT("Ready"),TEXT("HandsBlocked"),TEXT("OneFreeSlot")})
  {
   if(Route==TEXT("HeldAction")&&FString(Condition)==TEXT("Stale"))continue;
   const FString Case=TEXT("Station/")+Route+TEXT("/")+Condition;Names.Add(Case);Commands.Add(Case);
  }
 for(const FString& Route:Routes)if(!Route.StartsWith(TEXT("ToTrash")))
 {const FString Case=TEXT("Raid/")+Route+TEXT("/Available");Names.Add(Case);Commands.Add(Case);}
}
bool FPDStationDiscardRoutesTest::RunTest(const FString& Case)
{
 using namespace PDStationDiscardTests;
 TArray<FString> Parts;Case.ParseIntoArray(Parts,TEXT("/"));const FString& Route=Parts[1];const FString& Condition=Parts[2];
 const bool bStation=Parts[0]==TEXT("Station");FFixture F(bStation);
 const bool bToTrash=Route.StartsWith(TEXT("ToTrash"));
 const bool bEquipment=Route.StartsWith(TEXT("Equipped"))||Route==TEXT("Helmet")||Route==TEXT("Backpack")||Route==TEXT("Vest")||
  (bToTrash&&Route!=TEXT("ToTrashMaterial")&&Route!=TEXT("ToTrashStoredWeapon"));
 const bool bStash=Route.StartsWith(TEXT("Stash"));
 if(Route.EndsWith(TEXT("Empty")))
 {
  auto Empty=F.Inventory->MakeSnapshot();int32 First=Route.Contains(TEXT("Backpack"))?F.BagFirst:F.VestFirst;int32 Count=Route.Contains(TEXT("Backpack"))?4:3;
  Empty.Inventory.RemoveAll([&](const auto& E){return E.SlotIndex>=First&&E.SlotIndex<First+Count;});
  check(F.Inventory->ServerApplySnapshot(Empty,F.Error));check(F.Inventory->ServerSelectEquipmentSlot(0));
 }
 if(bToTrash)check(F.Commands->ServerOpenContainer(F.Trash));
 const int32 Slot=Route==TEXT("BackpackCargo")?F.BagFirst:Route==TEXT("VestCargo")?F.VestFirst:
  Route==TEXT("StoredWeapon")||Route==TEXT("EquippedOtherWeapon")||Route==TEXT("StashWeapon")||Route==TEXT("ToTrashOtherWeapon")||Route==TEXT("ToTrashStoredWeapon")?1:
  Route.Contains(TEXT("Helmet"))?2:Route.Contains(TEXT("Vest"))?3:Route.Contains(TEXT("Backpack"))?4:0;
 const auto& Store=bEquipment?F.Inventory->GetEquipment():bStash?F.Inventory->GetStash():F.Inventory->GetContainer();
 const FPDItemInstance Source=Route==TEXT("HeldAction")?*F.Inventory->GetEquipment().FindBySlot(0):*Store.FindBySlot(Slot);
 const int32 Quantity=bEquipment||Route.Contains(TEXT("Weapon"))||Route==TEXT("HeldAction")?1:
  Route==TEXT("PocketMaterial")||Route==TEXT("StashMaterial")?4:Source.Quantity;
 if(Condition==TEXT("TrashFull"))F.FillTrash();
 if(Condition==TEXT("OneFreeSlot"))F.FillTrash(1);
 const bool bPreferredSlotWasEmpty=F.Trash&&!F.Trash->GetContainer().FindBySlot(27);
 F.SetCondition(Condition);
 if(Condition==TEXT("HandsBlocked"))F.Body->GetAbilitySystemComponent()->AddLooseGameplayTag(TAG_PD_State_HandsBlocked);
 const bool bHasCargo=(Route.Contains(TEXT("Backpack"))||Route.Contains(TEXT("Vest")))&&!Route.EndsWith(TEXT("Empty"))&&bEquipment;
 const bool bRejected=Condition==TEXT("TrashFull")||Condition==TEXT("Stale")||Condition==TEXT("ExchangeBlocked")||Condition==TEXT("Ready")||Condition==TEXT("HandsBlocked")||
  (Condition==TEXT("OneFreeSlot")&&bHasCargo)||(!bStation&&bStash);
 const int32 BeforeOwned=F.Owned(Source.ItemId),BeforeTrash=F.Trash?F.Trash->GetContainer().CountByItemId(Source.ItemId):0;
 const int32 BeforeRevision=F.Inventory->GetRevision(),BeforeTrashRevision=F.Trash?F.Trash->GetRevision():0;
 const int32 BeforeSlots=F.Inventory->GetSlotCapacity();const float BeforeWeight=F.Inventory->GetMaxWeight();
 const auto Snapshot=F.Inventory->MakeSnapshot();const auto* HeldBefore=F.Hand->GetHeldItem();
 if(Route==TEXT("HeldAction"))F.Hand->TryDropHeldItem();
 else
 {
  FPDInventoryCommand C;C.Type=bEquipment?EPDInventoryCommandType::DropEquipment:bStash?EPDInventoryCommandType::DropFromStash:EPDInventoryCommandType::Drop;
  C.SourceSlot=Slot;C.Quantity=bEquipment?0:Quantity;C.ExpectedSourceId=Source.InstanceId;C.ExpectedSourceQuantity=Source.Quantity;
  if(bToTrash){C.Type=bEquipment?EPDInventoryCommandType::PutEquipmentIntoContainer:EPDInventoryCommandType::PutIntoContainer;C.TargetSlot=27;}
  if(Condition==TEXT("Stale"))C.ExpectedSourceId=FGuid::NewGuid();
  F.Commands->SubmitCommand(C);
 }
 TestEqual(TEXT("Safe pocket remains protected"),F.Inventory->GetSafePocket().CountByItemId(MaterialId),2);
 TestTrue(TEXT("Result remains a valid saved snapshot"),F.Inventory->ValidateSnapshot(F.Inventory->MakeSnapshot(),F.Error));
 if(bRejected)
 {
  TestEqual(TEXT("Failure preserves inventory revision"),F.Inventory->GetRevision(),BeforeRevision);
  TestEqual(TEXT("Failure preserves source quantity"),F.Owned(Source.ItemId),BeforeOwned);
  TestEqual(TEXT("Failure preserves storage slots"),F.Inventory->GetSlotCapacity(),BeforeSlots);
  TestEqual(TEXT("Failure preserves storage weight"),F.Inventory->GetMaxWeight(),BeforeWeight);
  TestTrue(TEXT("Failure preserves the held actor"),F.Hand->GetHeldItem()==HeldBefore);
  TestEqual(TEXT("Failure creates no ground items"),F.Ground().Num(),0);
  if(F.Trash)TestEqual(TEXT("Failure leaves the entire trash unchanged"),F.Trash->GetRevision(),BeforeTrashRevision);
  const auto Same=[&](const TArray<FPDItemContainerEntry>& Entries,const FPDItemContainer& Current)
  {for(const auto& E:Entries){const auto* I=Current.FindBySlot(E.SlotIndex);TestTrue(TEXT("Failure preserves exact instance, slot and ammo"),I&&*I==E.Item);}};
  Same(Snapshot.Inventory,F.Inventory->GetContainer());Same(Snapshot.Equipment,F.Inventory->GetEquipment());Same(Snapshot.Stash,F.Inventory->GetStash());
 }
 else
 {
  TestEqual(TEXT("Exactly the requested source quantity leaves ownership"),BeforeOwned-F.Owned(Source.ItemId),Quantity);
  if(bStation)
  {
   TestEqual(TEXT("Station always uses trash"),F.Trash->GetContainer().CountByItemId(Source.ItemId)-BeforeTrash,Quantity);
   TestEqual(TEXT("Station never spawns world pickups"),F.Ground().Num(),0);
   if(bToTrash&&bPreferredSlotWasEmpty)TestTrue(TEXT("Direct drag keeps its chosen empty trash slot"),F.Trash->GetContainer().FindBySlot(27)&&F.Trash->GetContainer().FindBySlot(27)->ItemId==Source.ItemId);
   if(Source.Quantity==Quantity&&!F.Catalog->FindDefinition(Source.ItemId)->SupportsStacking())
   {const auto* I=F.Trash->GetContainer().FindByInstanceId(Source.InstanceId);TestTrue(TEXT("Trash preserves exact item identity and loaded ammo"),I&&*I==Source);}
   if(bHasCargo)
   {
    const int32 Cargo=Route.Contains(TEXT("Backpack"))?4:6;
    TestEqual(TEXT("Contents accompany their worn container"),F.Trash->GetContainer().CountByItemId(MaterialId),Cargo);
    if(Route.Contains(TEXT("Backpack")))TestEqual(TEXT("All backpack stacks accompany it"),F.Trash->GetContainer().CountByItemId(RareId),1);
   }
  }
  else
  {
   TestEqual(TEXT("Raid retains ground dropping"),F.GroundCount(Source.ItemId),Quantity);
   if(bHasCargo)TestEqual(TEXT("Raid retains worn container spills"),F.GroundCount(MaterialId),Route==TEXT("Backpack")?4:6);
  }
 }
 return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPDStationDiscardEdgesTest,"PADO.Inventory.StationDiscard.Transactions",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
void FPDStationDiscardEdgesTest::GetTests(TArray<FString>& Names,TArray<FString>& Commands) const
{
 for(const TCHAR* Name:{TEXT("BatchRetry"),TEXT("DuplicateRequest"),TEXT("SharedTrash"),TEXT("UntrackedHeld"),TEXT("MissingDestination"),TEXT("StackCapacity"),TEXT("OverflowUnequip"),TEXT("OverflowStash"),TEXT("OverflowContainer")})
 {Names.Add(Name);Commands.Add(Name);}
}
bool FPDStationDiscardEdgesTest::RunTest(const FString& Case)
{
 using namespace PDStationDiscardTests;
 FFixture F;
 const auto Drop=[&](int32 Slot)
 {FPDInventoryCommand C;const auto* I=F.Inventory->GetEquipment().FindBySlot(Slot);check(I);C.Type=EPDInventoryCommandType::DropEquipment;C.SourceSlot=Slot;C.ExpectedSourceId=I->InstanceId;C.ExpectedSourceQuantity=I->Quantity;return C;};
 if(Case==TEXT("BatchRetry"))
 {
  const auto C=Drop(4);const auto Before=F.Inventory->MakeSnapshot();const int32 Revision=F.Inventory->GetRevision();F.FillTrash(1);
  auto Result=F.Inventory->ServerExecuteCommand(C);
  TestEqual(TEXT("One remaining slot cannot accept the whole worn bag batch"),Result.Status,EPDInventoryCommandStatus::StationTrashFull);
  TestEqual(TEXT("A batch rejection leaves trash untouched"),F.Trash->GetContainer().GetUsedSlotCount(),99);
  TestEqual(TEXT("A batch rejection leaves inventory untouched"),F.Inventory->GetRevision(),Revision);
  TestTrue(TEXT("Rejected batch leaves cargo in its original slot"),*F.Inventory->GetContainer().FindBySlot(F.BagFirst)==Before.Inventory[2].Item);
  F.Trash->ServerCommitContainer(FPDItemContainer(100,FPDItemContainer::UnlimitedWeight));
  Result=F.Inventory->ServerExecuteCommand(C);
  TestEqual(TEXT("The exact same request succeeds after room is freed"),Result.Status,EPDInventoryCommandStatus::Applied);
  TestEqual(TEXT("Bag plus every content stack commits together"),F.Trash->GetContainer().GetUsedSlotCount(),3);
  TestEqual(TEXT("Retry creates no ground actors"),F.Ground().Num(),0);
 }
 else if(Case==TEXT("DuplicateRequest"))
 {
  const auto C=Drop(0);TestEqual(TEXT("First discard succeeds"),F.Inventory->ServerExecuteCommand(C).Status,EPDInventoryCommandStatus::Applied);
  const int32 Rev=F.Trash->GetRevision();TestEqual(TEXT("Duplicate request is stale"),F.Inventory->ServerExecuteCommand(C).Status,EPDInventoryCommandStatus::Stale);
  TestEqual(TEXT("Duplicate does not change trash"),F.Trash->GetRevision(),Rev);
  TestEqual(TEXT("Only one rifle was discarded"),F.Trash->GetContainer().CountByItemId(TAG_PD_Item_Id_Weapon_AssaultRifle),1);
  TestFalse(TEXT("Discarded held actor is gone"),F.Hand->HasHeldItem());
 }
 else if(Case==TEXT("SharedTrash"))
 {
  F.FillTrash(1);auto* Guest=PDCharacterTestUtils::SpawnPlayerCharacter(F.World);check(PDCharacterTestUtils::ConfigureHolderSocket(Guest));
  auto* GI=UPDInventoryComponent::FindForPawn(Guest);GI->SetCatalogOverride(F.Catalog);FPDPersonalItemSnapshot Seed;Seed.Inventory={Entry(0,HelmetId)};check(GI->ServerApplySnapshot(Seed,F.Error));
  auto* S=FindFProperty<FStructProperty>(APDStationGameState::StaticClass(),TEXT("Snapshot"))->ContainerPtrToValuePtr<FPDStationSnapshot>(F.Station);S->Participants.AddDefaulted_GetRef().PlayerState=Guest->GetPlayerState();
  TestEqual(TEXT("First player reserves the final slot"),F.Inventory->ServerExecuteCommand(Drop(2)).Status,EPDInventoryCommandStatus::Applied);
  FPDInventoryCommand C;C.Type=EPDInventoryCommandType::Drop;C.SourceSlot=0;C.Quantity=1;C.ExpectedSourceId=Seed.Inventory[0].Item.InstanceId;C.ExpectedSourceQuantity=1;
  TestEqual(TEXT("Second player cannot overfill shared trash"),GI->ServerExecuteCommand(C).Status,EPDInventoryCommandStatus::StationTrashFull);
  TestEqual(TEXT("Second player's source remains"),GI->CountByItemId(HelmetId),1);
  TestEqual(TEXT("Shared trash stays at its exact capacity"),F.Trash->GetContainer().GetUsedSlotCount(),100);
 }
 else if(Case==TEXT("UntrackedHeld"))
 {
  check(F.Hand->DestroyHeldItem());const auto Item=FPDItemInstance::MakeNew(TAG_PD_Item_Id_Weapon_AssaultRifle,1);
  auto* Actor=APDWorldItemActor::SpawnFromInstance(F.World,APDWorldItemActor::StaticClass(),F.Catalog->FindDefinition(Item.ItemId),Item,FTransform::Identity);check(F.Hand->TryPickUp(Actor));
  F.FillTrash();TestFalse(TEXT("Full trash preserves a BP-issued held item"),F.Hand->DropHeldItemUsingSettings(FVector::ZeroVector));
  TestTrue(TEXT("Original held actor remains"),F.Hand->GetHeldItem()==Actor);TestEqual(TEXT("Failed raw held discard leaves no pickup"),F.Ground().Num(),0);
  F.Trash->ServerCommitContainer(FPDItemContainer(100,FPDItemContainer::UnlimitedWeight));
  TestTrue(TEXT("Untracked actual item can enter station trash"),F.Hand->DropHeldItemUsingSettings(FVector::ZeroVector));
  TestTrue(TEXT("Actual item identity is retained"),F.Trash->GetContainer().FindByInstanceId(Item.InstanceId)!=nullptr);
  TestTrue(TEXT("Its actor is destroyed"),Actor->IsActorBeingDestroyed());TestFalse(TEXT("Hand is empty"),F.Hand->HasHeldItem());
 }
 else if(Case==TEXT("MissingDestination"))
 {
  auto* P=FindFProperty<FObjectProperty>(APDStationGameState::StaticClass(),TEXT("StationTrash"));check(P);P->SetObjectPropertyValue_InContainer(F.Station,nullptr);
  const int32 Rev=F.Inventory->GetRevision();TestEqual(TEXT("Missing destination fails closed"),F.Inventory->ServerExecuteCommand(Drop(0)).Status,EPDInventoryCommandStatus::NotReady);
  TestEqual(TEXT("Missing trash preserves inventory"),F.Inventory->GetRevision(),Rev);TestTrue(TEXT("Missing trash preserves hand"),F.Hand->HasHeldItem());TestEqual(TEXT("Missing trash never falls back to ground"),F.Ground().Num(),0);
  P->SetObjectPropertyValue_InContainer(F.Station,F.Trash);
 }
 else if(Case==TEXT("StackCapacity"))
 {
  F.FillTrash(1);auto Plan=F.Trash->GetContainer();check(Plan.TryAddAll(FPDItemInstance::MakeNew(MaterialId,19),*F.Catalog)==EPDItemContainerResult::Success);F.Trash->ServerCommitContainer(MoveTemp(Plan));
  const auto Source=*F.Inventory->GetContainer().FindBySlot(0);FPDInventoryCommand C;C.Type=EPDInventoryCommandType::Drop;C.SourceSlot=0;C.Quantity=4;C.ExpectedSourceId=Source.InstanceId;C.ExpectedSourceQuantity=Source.Quantity;
  TestEqual(TEXT("Partial merge space is not enough for an entire discard"),F.Inventory->ServerExecuteCommand(C).Status,EPDInventoryCommandStatus::StationTrashFull);
  TestEqual(TEXT("Failed partial merge preserves destination quantity"),F.Trash->GetContainer().CountByItemId(MaterialId),19);
  TestTrue(TEXT("Failed partial merge preserves source identity and quantity"),*F.Inventory->GetContainer().FindBySlot(0)==Source);
  C.Quantity=1;TestEqual(TEXT("A discard that completely fits in an existing stack succeeds"),F.Inventory->ServerExecuteCommand(C).Status,EPDInventoryCommandStatus::Applied);
  TestEqual(TEXT("Existing stack is filled without a new slot"),F.Trash->GetContainer().CountByItemId(MaterialId),20);
 }
 else
 {
  // Removing a section through a non-discard action must not leak its excess onto the station floor.
  auto Full=F.Inventory->MakeSnapshot();for(int32 Slot=0;Slot<F.Inventory->GetSlotCapacity();++Slot)
  {if(Slot>=F.BagFirst&&Slot<F.BagFirst+4)continue;Full.Inventory.RemoveAll([&](const auto& E){return E.SlotIndex==Slot;});Full.Inventory.Add(Entry(Slot,RareId));}
  check(F.Inventory->ServerApplySnapshot(Full,F.Error));check(F.Inventory->ServerSelectEquipmentSlot(0));
  auto C=Drop(4);auto* Box=F.World->SpawnActor<APDLootBoxActor>();Box->GetLootContainer()->SetCatalogOverride(F.Catalog);
  if(Case==TEXT("OverflowUnequip"))C.Type=EPDInventoryCommandType::Unequip;
  else if(Case==TEXT("OverflowStash"))C.Type=EPDInventoryCommandType::PutEquipmentIntoStash;
  else C.Type=EPDInventoryCommandType::PutEquipmentIntoContainer;
  const auto Execute=[&]
  {
   if(Case==TEXT("OverflowStash"))return F.Inventory->ServerExecuteStashCommand(C);
   if(Case==TEXT("OverflowContainer"))return F.Inventory->ServerExecuteContainerCommand(C,*Box->GetLootContainer());
   return F.Inventory->ServerExecuteCommand(C);
  };
  F.FillTrash();const int32 Rev=F.Inventory->GetRevision();
  TestEqual(TEXT("No room for overflow preserves the whole equipment operation"),Execute().Status,EPDInventoryCommandStatus::StationTrashFull);
  TestEqual(TEXT("Rejected overflow preserves source revision"),F.Inventory->GetRevision(),Rev);TestEqual(TEXT("Rejected overflow does not enter other container"),Box->GetLootContainer()->GetContainer().GetUsedSlotCount(),0);
  F.Trash->ServerCommitContainer(FPDItemContainer(100,FPDItemContainer::UnlimitedWeight));
  TestEqual(TEXT("Overflow operation succeeds when the entire excess fits"),Execute().Status,EPDInventoryCommandStatus::Applied);
  TestTrue(TEXT("Station overflow reaches trash"),!F.Trash->GetContainer().IsEmpty());TestEqual(TEXT("Station overflow never reaches ground"),F.Ground().Num(),0);
 }
 return true;
}
#endif
