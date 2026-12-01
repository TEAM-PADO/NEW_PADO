#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Character/PDHealthComponent.h"
#include "Core/Raid/PDRaidGameMode.h"
#include "Core/Raid/PDRaidGameState.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Components/BoxComponent.h"
#include "Interaction/Component/PDInteractionComponent.h"
#include "Inventory/Loot/PDCorpseLootComponent.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#include "UI/Map/PDMapUIUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRevivePromptTest,"PADO.UI.RaidHUD.RevivePrompt",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDRevivePromptTest::RunTest(const FString&)
{
 TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>(GEngine));
 Instance->InitializeStandalone();
 UWorld* World=Instance->GetWorld();
 World->InitializeActorsForPlay(FURL());
 auto* Source=PDCharacterTestUtils::SpawnPlayerCharacter(World,FVector(0,0,100));
 auto* Target=PDCharacterTestUtils::SpawnPlayerCharacter(World,FVector(150,0,100));
 auto* PC=World->SpawnActor<APlayerController>();
 PC->PlayerState=Source->GetPlayerState(); PC->SetPawn(Source);
 TStrongObjectPtr<ULocalPlayer> Player(NewObject<ULocalPlayer>(GEngine)); Player->PlayerController=PC;
 TStrongObjectPtr<UPDRaidHUDViewModel> VM(NewObject<UPDRaidHUDViewModel>()); VM->InitializeViewModel(Player.Get());
 Target->GetPlayerState()->SetPlayerName(TEXT("Ally"));
 auto* Health=Target->GetHealthComponent();
 VM->RefreshRevivePrompt(); TestFalse(TEXT("Healthy ally has no revive prompt"),VM->bShowRevivePrompt);
 FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(),TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Health,true);
 UPDGE_Damage::ApplyDamage(*Source->GetPDAbilitySystemComponent(),*Target->GetPDAbilitySystemComponent(),100.f,nullptr);
 TestTrue(TEXT("Actual damage downs the ally"),Health->IsDowned());
 VM->Refresh();
 TestTrue(TEXT("Actual E interaction target produces revive prompt"),VM->bShowRevivePrompt);
 TestEqual(TEXT("Revive prompt identifies selected ally"),VM->ReviveTargetName.ToString(),FString(TEXT("Ally")));
 TestTrue(TEXT("Unmapped test context uses E"),VM->ReviveInteractKey==EKeys::E);
 if(FApp::CanEverRender())
 {
  TStrongObjectPtr<UPDRaidHUDWidget> Screen(CreateWidget<UPDRaidHUDWidget>(Instance.Get(),UPDRaidHUDWidget::StaticClass()));
  auto Slate=Screen->TakeWidget();
  FindFProperty<FObjectProperty>(UPDRaidHUDWidget::StaticClass(),TEXT("ViewModel"))->SetObjectPropertyValue_InContainer(Screen.Get(),VM.Get());
  FWidgetRenderer Renderer(false);
  auto* RenderTarget=Renderer.DrawWidget(Slate,FVector2D(1280,720));
  if(TestNotNull(TEXT("Revive HUD rendered"),RenderTarget))
  {
   FBufferArchive Bytes; const FString Dir=FPaths::ProjectSavedDir()/TEXT("Automation/RaidHUD");IFileManager::Get().MakeDirectory(*Dir,true);
   TestTrue(TEXT("Revive HUD captured"),FImageUtils::ExportRenderTarget2DAsPNG(RenderTarget,Bytes)&&FFileHelper::SaveArrayToFile(Bytes,*(Dir/TEXT("HUD_RevivePrompt.png"))));
  }
 }
 TestTrue(TEXT("Core starts revival through existing API"),Source->GetHealthComponent()->TryStartRevive(Target));
 VM->RefreshRevivePrompt(); TestFalse(TEXT("Prompt hides while revival is already running"),VM->bShowRevivePrompt);
 Source->GetHealthComponent()->CancelRevive();
 VM->RefreshRevivePrompt(); TestTrue(TEXT("Cancel restores the usable prompt"),VM->bShowRevivePrompt);
 auto* Wall=World->SpawnActor<AActor>(); auto* Box=NewObject<UBoxComponent>(Wall);Wall->SetRootComponent(Box);Box->SetBoxExtent(FVector(10,60,150));Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);Box->SetCollisionResponseToAllChannels(ECR_Ignore);Box->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);Box->RegisterComponent();Wall->SetActorLocation(FVector(75,0,150));
 VM->RefreshRevivePrompt(); TestFalse(TEXT("Wall blocks the prompt using core visibility checks"),VM->bShowRevivePrompt);Wall->Destroy();
 Target->SetActorLocation(FVector(1000,0,100));VM->RefreshRevivePrompt();TestFalse(TEXT("Out-of-range ally has no prompt"),VM->bShowRevivePrompt);
 Target->SetActorLocation(FVector(150,0,100));Health->Revive();VM->RefreshRevivePrompt();TestFalse(TEXT("Revived ally has no prompt"),VM->bShowRevivePrompt);
 VM->DeinitializeViewModel();Instance->Shutdown();GEngine->DestroyWorldContext(World);World->DestroyWorld(false);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidAllyMarkerTest, "PADO.UI.RaidHUD.AllyMarkers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaidAllyMarkerTest::RunTest(const FString&)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	auto* Mode = World->SpawnActor<APDRaidGameMode>();
	auto* Raid = World->SpawnActor<APDRaidGameState>();
	Mode->GameState = Raid;
	World->SetGameState(Raid);
	FindFProperty<FObjectProperty>(UWorld::StaticClass(), TEXT("AuthorityGameMode"))->SetObjectPropertyValue_InContainer(World, Mode);
	FindFProperty<FNameProperty>(AGameState::StaticClass(), TEXT("MatchState"))->SetPropertyValue_InContainer(Raid, MatchState::InProgress);
	const FVector Eye(0, 0, 200);
	auto* Viewer = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(0, 0, 100));
	auto* Ally = PDCharacterTestUtils::SpawnPlayerCharacter(World, FVector(400, 0, 100));
	auto* AllyController = World->SpawnActor<APlayerController>();
	APlayerState* AllyState = Ally->GetPlayerState();
	AllyController->PlayerState = AllyState;
	AllyState->SetOwner(AllyController);
	AllyController->Possess(Ally);
	Raid->InitializeRaidParticipants({Viewer->GetPlayerState(), AllyState});
	auto* HUD = CreateWidget<UPDRaidHUDWidget>(World);
	if (!TestNotNull(TEXT("Raid HUD"), HUD)) return false;
	const TSharedRef<SWidget> Slate = HUD->TakeWidget();
	for (const TCHAR* Name : {TEXT("Ping_0"), TEXT("Text_Heading")})
	{
		if (auto* Widget = HUD->GetWidgetFromName(Name)) Widget->RemoveFromParent();
		TestNull(FString::Printf(TEXT("The old dependency %s is absent"), Name), HUD->GetWidgetFromName(Name));
	}
	if (!TestNotNull(TEXT("Compass has a dedicated downed marker anchor"), HUD->CompassDownedMarkerAnchor.Get())) return false;
	const auto MapPosition = [&]()
	{
		return Raid->GetRaidMapPositions().FindByPredicate([AllyState](const FPDRaidMapPosition& Entry) { return Entry.PlayerState == AllyState; });
	};
	const auto Refresh = [&](bool bInView = true)
	{
		Raid->RefreshRaidMapPositions();
		HUD->RefreshAllyMarkers(*Raid, *Viewer, Eye, [bInView](const FVector& Anchor, FVector2D& Position)
		{
			Position = FVector2D(Anchor.Y, Anchor.Z);
			return bInView;
		});
	};
	const auto HasWorldMarker = [&](EPDLifeState LifeState)
	{
		return HUD->AllyMarkers.Num() == 1 && HUD->AllyMarkers[0].LifeState == LifeState && HUD->AllyMarkers[0].Body.Get() == Ally;
	};
	const auto RefreshCompass = [&](TConstArrayView<FPDRaidMapPosition> Positions)
	{
		HUD->RefreshCompassDownedMarkers(Positions, *Viewer->GetPlayerState(), Eye, 0.f);
	};
	Refresh();
	TestTrue(TEXT("Alive ally has the regular map marker"), MapPosition() && MapPosition()->LifeState == EPDLifeState::Alive);
	TestTrue(TEXT("Alive ally has no world status marker"), HUD->AllyMarkers.IsEmpty());
	RefreshCompass(Raid->GetRaidMapPositions());
	TestTrue(TEXT("Alive ally has no compass marker"), HUD->CompassDownedMarkers.IsEmpty());

	auto* Health = Ally->GetHealthComponent();
	FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Health, true);
	UPDGE_Damage::ApplyDamage(*Viewer->GetPDAbilitySystemComponent(), *Ally->GetPDAbilitySystemComponent(), 100.f, nullptr);
	TestFalse(TEXT("Revival is out of reach at this distance"), Viewer->GetInteractionComponent()->CanReachTarget(Ally));
	Refresh();
	TestTrue(TEXT("Downed ally is marked past interaction reach"), HasWorldMarker(EPDLifeState::Downed));
	TestTrue(TEXT("Map shows downed state at the ally's position"), MapPosition() && MapPosition()->LifeState == EPDLifeState::Downed
		&& MapPosition()->Location.Equals(Ally->GetActorLocation()));
	Refresh(false);
	TestTrue(TEXT("Downed marker is hidden when offscreen"), HUD->AllyMarkers.IsEmpty());

	Ally->SetActorLocation(FVector(650, 0, 100));
	Refresh();
	TestTrue(TEXT("Distant downed ally remains on the map beyond world marker reach"), HUD->AllyMarkers.IsEmpty() && MapPosition()
		&& MapPosition()->LifeState == EPDLifeState::Downed && MapPosition()->Location.Equals(Ally->GetActorLocation()));
	RefreshCompass(Raid->GetRaidMapPositions());
	TestTrue(TEXT("Compass points to a downed ally beyond the world marker range"), HUD->CompassDownedMarkers.Num() == 1
		&& FMath::IsNearlyZero(HUD->CompassDownedMarkers[0].Offset)
		&& HUD->CompassDownedMarkers[0].Distance.EqualTo(PDMapUI::DistanceText(6.5f)));

	const FPDRaidMapPosition CompassPositions[] = {
		{World->SpawnActor<APlayerState>(), FVector(20000, -250, 100), EPDLifeState::Downed},
		{AllyState, FVector(400, 0, 100), EPDLifeState::Downed},
		{World->SpawnActor<APlayerState>(), FVector(-10000, 100, 100), EPDLifeState::Downed},
		{World->SpawnActor<APlayerState>(), FVector(0, 2000, 100), EPDLifeState::Downed},
		{Viewer->GetPlayerState(), FVector(100, 0, 100), EPDLifeState::Downed},
	};
	RefreshCompass(CompassPositions);
	const auto& Markers = HUD->CompassDownedMarkers;
	if (TestEqual(TEXT("Overlapping and edge-clamped compass markers are culled"), Markers.Num(), 2))
	{
		TestTrue(TEXT("The closest ally wins even when a farther ally is received first"), Markers[0].Distance.EqualTo(PDMapUI::DistanceText(4.f)));
		TestTrue(TEXT("A second direction remains visible, with the nearer edge marker"), Markers[1].Distance.EqualTo(PDMapUI::DistanceText(20.f))
			&& FMath::IsNearlyEqual(Markers[1].Offset, HUD->CompassPingReach));
	}
	if (FApp::CanEverRender())
	{
		FWidgetRenderer Renderer(false);
		Renderer.DrawWidget(Slate, FVector2D(1280, 720));
		if (auto* Target = Renderer.DrawWidget(Slate, FVector2D(1280, 720)))
		{
			TestTrue(TEXT("Dedicated anchor is laid out without the original ping and heading"), HUD->CompassDownedMarkerAnchor->GetPaintSpaceGeometry().GetLocalSize().GetMin() > 0.f);
			FBufferArchive Bytes;
			const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD");
			IFileManager::Get().MakeDirectory(*Directory, true);
			TestTrue(TEXT("Compass capture saved"), FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes)
				&& FFileHelper::SaveArrayToFile(Bytes, *(Directory / TEXT("HUD_CompassDowned.png"))));
		}
	}
	Ally->SetActorLocation(FVector(150, 0, 100));
	Health->Revive();
	Refresh();
	TestTrue(TEXT("Revival restores the regular marker and clears the world status"), HUD->AllyMarkers.IsEmpty()
		&& MapPosition() && MapPosition()->LifeState == EPDLifeState::Alive);
	RefreshCompass(Raid->GetRaidMapPositions());
	TestTrue(TEXT("Revival clears the compass marker"), HUD->CompassDownedMarkers.IsEmpty());

	TestTrue(TEXT("Ally dies"), Health->Kill(Viewer, Viewer));
	TestTrue(TEXT("Death can resolve to failure"), Raid->FailParticipant(AllyState));
	Mode->EnterSpectating(AllyState, false);
	TestNull(TEXT("The spectator no longer possesses the body"), AllyController->GetPawn());
	Refresh();
	TestTrue(TEXT("Corpse is marked in the world after unpossession"), HasWorldMarker(EPDLifeState::Dead));
	TestTrue(TEXT("Map marks the corpse's access location after unpossession"), MapPosition() && MapPosition()->LifeState == EPDLifeState::Dead
		&& MapPosition()->Corpse == Ally && MapPosition()->Location.Equals(Ally->GetCorpseLootComponent()->GetAccessLocation()));
	RefreshCompass(Raid->GetRaidMapPositions());
	TestTrue(TEXT("Corpses have no compass marker"), HUD->CompassDownedMarkers.IsEmpty());
	Raid->MarkParticipantLeaving(AllyState);
	Refresh();
	TestTrue(TEXT("Departing ally's markers are removed"), HUD->AllyMarkers.IsEmpty() && !MapPosition());
	return true;
}
#endif
