#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Components/ProgressBar.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UI/Combat/PDHitFeedbackSubsystem.h"
#include "AbilitySystem/Definition/PDFireActionDefinition.h"
#include "AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "AbilitySystemGlobals.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "Settings/PDGameUserSettings.h"
#include "UI/HUD/PDHUDSettings.h"
#include "UI/PDUISettings.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/Border.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "AbilitySystem/Attribute/PDHealthAttributeSet.h"
#include "AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "AbilitySystem/Tag/PDAbilityGameplayTags.h"
#include "Character/PDHealthComponent.h"
#include "Character/Struct/PDLifeStateChangedMessage.h"
#include "Character/Tag/PDCharacterGameplayTags.h"
#include "Character/PDPlayerState.h"
#include "Core/Raid/PDRaidGameState.h"
#include "CommonInputSettings.h"
#include "ICommonInputModule.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameMode.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Inventory/PDInventoryComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/Trait/PDItemMagazineTrait.h"
#include "Item/Component/PDWeaponMagazineComponent.h"
#include "Item/PDWorldItemActor.h"
#include "CommonTextBlock.h"
#include "UI/Raid/PDRaidLoadingWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidHUDExtractionTest, "PADO.UI.RaidHUD.ExtractionSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRaidHUDExtractionTest::RunTest(const FString&)
{
	TArray<FPDRaidHUDExtraction> Points;
	for (int32 I = 0; I < 3; ++I)
	{
		auto& Point = Points.AddDefaulted_GetRef();
		Point.Id = FName(*FString::Printf(TEXT("Exit%d"), I));
		Point.Name = FText::FromName(Point.Id);
		Point.Location = FVector(I * 100, 0, 0);
	}
	TestEqual(TEXT("Nearest exit is chosen from the pawn location"), UPDRaidHUDViewModel::FindNearestExtraction(Points, FVector(180,0,0)), 2);
	TestEqual(TEXT("No exit does not invent one"), UPDRaidHUDViewModel::FindNearestExtraction({}, FVector::ZeroVector), INDEX_NONE);
	auto* VM = NewObject<UPDRaidHUDViewModel>();
	VM->SetExtractionPoints(Points);
	VM->SelectedExtraction = Points[0].Id;
	VM->ToggleExtractionList();
	TestTrue(TEXT("First O opens the list"), VM->bExtractionListOpen);
	TestEqual(TEXT("First O keeps the current selection"), VM->SelectedExtraction, Points[0].Id);
	VM->ToggleExtractionList();
	TestEqual(TEXT("Second O advances one exit"), VM->SelectedExtraction, Points[1].Id);
	VM->AdvanceUI(GetDefault<UPDUISettings>()->ExtractionListFoldSeconds + .1f);
	TestFalse(TEXT("Idle list folds"), VM->bExtractionListOpen);
	VM->ToggleExtractionList();
	TestEqual(TEXT("Reopening keeps selection"), VM->SelectedExtraction, Points[1].Id);
	Points[1].bAvailable = false;
	VM->SetExtractionPoints(Points);
	TestEqual(TEXT("Unavailable exit is not automatically changed"), VM->SelectedExtraction, Points[1].Id);
	TestFalse(TEXT("Unavailable exit reports its actual state"), VM->GetSelectedExtraction()->bAvailable);
	Points.RemoveAt(1);
	VM->SetExtractionPoints(Points);
	TestNotNull(TEXT("Removed selected exit retains its name"), VM->GetSelectedExtraction());
	TestFalse(TEXT("Removed selected exit becomes unavailable"), VM->GetSelectedExtraction()->bAvailable);
	VM->HandleWorldChanged();
	TestTrue(TEXT("Travel clears old exits"), VM->Extractions.IsEmpty());
	TestFalse(TEXT("Travel clears old raid clock"), VM->HasRaidClock());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidHUDCandidateTest, "PADO.UI.RaidHUD.AmmoCandidate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRaidHUDCandidateTest::RunTest(const FString&)
{
	auto* VM = NewObject<UPDRaidHUDViewModel>();
	const FGameplayTag Basic = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
	const FGameplayTag Advanced = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Advanced"));
	FPDRaidHUDItem A; A.ItemId = Basic; A.Count = 30;
	FPDRaidHUDItem B; B.ItemId = Advanced; B.Count = 12;
	VM->AmmoChoices = { A, B };
	VM->CandidateAmmo = Basic;
	VM->LoadedAmmoId = Basic;
	VM->LoadedAmmo = 8;
	VM->bAmmoListOpen = true;
	VM->CycleAmmo(1);
	TestTrue(TEXT("Wheel changes only candidate"), VM->CandidateAmmo == Advanced);
	TestTrue(TEXT("Wheel leaves actual loaded ammo unchanged"), VM->LoadedAmmoId == Basic);
	TestEqual(TEXT("Wheel leaves ammo quantity unchanged"), VM->LoadedAmmo, 8);
	VM->CycleAmmo(1);
	TestTrue(TEXT("Wheel wraps"), VM->CandidateAmmo == Basic);
	TestTrue(TEXT("Esc consumes exactly one list cancellation"), VM->CancelLists());
	TestFalse(TEXT("Following Esc may open the menu"), VM->CancelLists());
	VM->ToggleAmmoList();
	TestFalse(TEXT("No controller or weapon cannot open a usable list"), VM->bAmmoListOpen);
	TestFalse(TEXT("Missing time is not shown as a live raid clock"), VM->HasRaidClock());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidHUDRenderTest, "PADO.UI.RaidHUD.StateAndRender",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRaidHUDRenderTest::RunTest(const FString&)
{
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* PC = World->SpawnActor<APlayerController>();
	auto* Body = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	auto* PS = Body->GetPlayerState<APDPlayerState>();
	TestTrue(TEXT("Test pawn has a usable hand socket"), PDCharacterTestUtils::ConfigureHolderSocket(Body));
	PC->PlayerState = PS;
	PC->SetPawn(Body);
	auto* Player = NewObject<ULocalPlayer>(GEngine);
	Player->PlayerController = PC;
	auto* State = World->SpawnActor<APDRaidGameState>();
	World->SetGameState(State);
	State->SetMatchState(MatchState::InProgress);
	auto* VM = NewObject<UPDRaidHUDViewModel>();
	VM->AddToRoot();
	VM->InitializeViewModel(Player);
	VM->Refresh();
	TestEqual(TEXT("Real health attributes reach the HUD"), VM->Health, PS->GetHealthAttributes()->GetHealth());
	TestEqual(TEXT("HUD identity uses the same player as map pings"), VM->SelfPlayerState.Get(), static_cast<APlayerState*>(PS));
	TestEqual(TEXT("HUD displays the actual local player name"), VM->SelfName.ToString(), PS->GetPlayerName());
	TestEqual(TEXT("Empty equipment keeps two slots"), VM->Weapons.Num(), 2);
	TestEqual(TEXT("Empty inventory keeps four quickslots"), VM->Quickslots.Num(), 4);
	// 실제 카탈로그와 인벤토리를 통해 장착·탄창·예비탄·퀵슬롯을 대조한다.
	UPDInventoryComponent* Inventory = PS->GetInventoryComponent();
	auto* Rifle = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/DA_Item_AssaultRifle.DA_Item_AssaultRifle"));
	if (TestNotNull(TEXT("Actual weapon definition loads"), Rifle))
	{
		// 실제 무기의 소켓 덮어쓰기를 시험용 손 메시에도 제공한다. 게임 에셋은 바꾸지 않는다.
		if (!Rifle->Presentation.HolderSocketNameOverride.IsNone())
		{
			if (auto* Attachment = Cast<UStaticMeshComponent>(Body->GetHeldItemComponent()->GetAttachmentComponent()))
			{
				auto* Socket = NewObject<UStaticMeshSocket>(Attachment->GetStaticMesh());
				Socket->SocketName = Rifle->Presentation.HolderSocketNameOverride;
				Attachment->GetStaticMesh()->Sockets.Add(Socket);
			}
		}
		AddInfo(FString::Printf(TEXT("Weapon %s socket override %s, hands blocked %d"), *Rifle->ItemId.ToString(), *Rifle->Presentation.HolderSocketNameOverride.ToString(), Body->GetHeldItemComponent()->AreHandsBlocked()));
		const auto* Magazine = Rifle->FindTrait<UPDItemMagazineTrait>();
		if (TestNotNull(TEXT("Weapon has magazine data"), Magazine))
		{
			FPDPersonalItemSnapshot Snapshot;
			for (int32 I = 0; I < 2; ++I)
			{
				auto& Entry = Snapshot.Equipment.AddDefaulted_GetRef();
				Entry.SlotIndex = I;
				Entry.Item = FPDItemInstance::MakeNew(Rifle->ItemId, 1);
				Entry.Item.LoadedAmmo = I == 0 ? FMath::Min(7, Magazine->Capacity) : 0;
				Entry.Item.LoadedAmmoItemId = I == 0 ? Magazine->StartingAmmoItemId : FGameplayTag();
			}
			FString Error;
			TestTrue(TEXT("Server restores two real weapons"), Inventory->ServerApplySnapshot(Snapshot, Error));
			if (!Error.IsEmpty()) AddInfo(Error);
			const FGameplayTag Basic = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
			const FGameplayTag Advanced = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Advanced"));
			const FGameplayTag ArmorPiercing = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.ArmorPiercing"));
			TestTrue(TEXT("Server supplies basic ammo"), Inventory->ServerCreateItem(Basic, 120) == EPDItemContainerResult::Success);
			TestTrue(TEXT("Server supplies advanced ammo"), Inventory->ServerCreateItem(Advanced, 30) == EPDItemContainerResult::Success);
			TestTrue(TEXT("Server supplies armor-piercing ammo"), Inventory->ServerCreateItem(ArmorPiercing, 6) == EPDItemContainerResult::Success);
			TestTrue(TEXT("Server selects the first weapon"), Inventory->ServerSelectEquipmentSlot(0));
			VM->Refresh();
			TestEqual(TEXT("Actual selected equipment reaches HUD"), VM->SelectedWeapon, 0);
			TestTrue(TEXT("Equipped item ID reaches HUD"), VM->Weapons[0].ItemId == Rifle->ItemId);
			TestTrue(TEXT("Magazine exists in HUD"), VM->bHasMagazine);
			if (const auto* Held = Body->GetHeldItemComponent()->GetHeldItem())
			{
				if (const auto* ActualMagazine = Held->GetMagazineComponent())
					TestEqual(TEXT("Actual magazine value reaches HUD"), VM->LoadedAmmo, ActualMagazine->GetCurrentMagazineAmmo());
			}
			else AddError(FString::Printf(TEXT("Test weapon was not equipped (pawn %s, catalog %s)."), *GetNameSafe(PS->GetPawn()), *GetNameSafe(Inventory->GetOwner())));
			TestEqual(TEXT("Reserve is only the loaded ammo type"), VM->ReserveAmmo, Inventory->CountByItemId(VM->LoadedAmmoId));
			const int32 LoadedBeforeConfirm = VM->LoadedAmmo;
			const int32 RevisionBeforeConfirm = Inventory->GetRevision();
			VM->ToggleAmmoList();
			VM->ToggleAmmoList();
			VM->Refresh();
			TestEqual(TEXT("Same ammo confirmation does not start a reload"), VM->LoadedAmmo, LoadedBeforeConfirm);
			TestEqual(TEXT("Same ammo confirmation does not change inventory"), Inventory->GetRevision(), RevisionBeforeConfirm);
			VM->ToggleAmmoList();
			TestTrue(TEXT("Actual compatible ammo opens the list"), VM->bAmmoListOpen);
			const int32 AmmoBefore = Inventory->CountByItemId(Basic);
			VM->CycleAmmo(1);
			TestEqual(TEXT("Candidate selection never consumes actual ammo"), Inventory->CountByItemId(Basic), AmmoBefore);
			TestEqual(TEXT("Advanced rifle ammo is the second choice"), VM->CandidateAmmo, Advanced);
			VM->CycleAmmo(1);
			TestEqual(TEXT("Armor-piercing rifle ammo is the third choice"), VM->CandidateAmmo, ArmorPiercing);
			TestEqual(TEXT("Manual reload accepts the selected armor-piercing round"),
				Inventory->ResolveReloadAmmo(*Magazine, VM->LoadedAmmo, VM->LoadedAmmoId, ArmorPiercing), ArmorPiercing);
			TestEqual(TEXT("Browsing the rare rounds leaves all six in reserve"), Inventory->CountByItemId(ArmorPiercing), 6);
			VM->CancelLists();
			TestTrue(TEXT("Server swaps to the second weapon"), Inventory->ServerSelectEquipmentSlot(1));
			VM->Refresh();
			TestEqual(TEXT("Server swap updates HUD slot number"), VM->SelectedWeapon, 1);
			TestFalse(TEXT("Weapon swap closes ammo candidate list"), VM->bAmmoListOpen);
			const int32 EmptyWeaponRevision = Inventory->GetRevision();
			TestEqual(TEXT("An unprimed weapon still has an empty magazine"), VM->LoadedAmmo, 0);
			TestFalse(TEXT("Showing reserve ammo never invents a loaded ammo type"), VM->LoadedAmmoId.IsValid());
			TestTrue(TEXT("Empty weapon reserve follows the existing R reload candidate"), VM->ReserveAmmoId == Inventory->ResolveReloadAmmo(*Magazine, 0, FGameplayTag(), FGameplayTag()));
			TestEqual(TEXT("Compatible inventory ammo is visible before the first reload"), VM->ReserveAmmo, Inventory->CountByItemId(Basic));
			VM->Refresh();
			TestEqual(TEXT("Displaying reserve never changes inventory"), Inventory->GetRevision(), EmptyWeaponRevision);
			const int32 BasicReserve = Inventory->CountByItemId(Basic);
			Inventory->ServerConsumeByItemId(Basic, BasicReserve);
			VM->Refresh();
			TestTrue(TEXT("With no loaded kind, reserve follows the next actually available kind"), VM->ReserveAmmoId == Advanced);
			TestEqual(TEXT("Reserve never sums different ammo kinds"), VM->ReserveAmmo, Inventory->CountByItemId(Advanced));
			Inventory->ServerCreateItem(Basic, BasicReserve);
			VM->Refresh();
			const FGameplayTag Heal = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"));
			Inventory->ServerCreateItem(Heal, 3);
			const auto* Entry = Inventory->GetContainer().GetEntries().FindByPredicate([Heal](const auto& E) { return E.Item.ItemId == Heal; });
			if (TestNotNull(TEXT("Actual recovery item exists"), Entry))
			{
				FPDInventoryCommand Command;
				Command.Type = EPDInventoryCommandType::RegisterQuickslot;
				Command.SourceSlot = Entry->SlotIndex;
				Command.ExpectedSourceId = Entry->Item.InstanceId;
				Command.ExpectedSourceQuantity = Entry->Item.Quantity;
				Command.TargetSlot = 0;
				TestTrue(TEXT("Server registers a recovery item"), Inventory->ServerExecuteCommand(Command).Status == EPDInventoryCommandStatus::Applied);
				VM->Refresh();
				TestEqual(TEXT("Quickslot shows actual combined inventory quantity"), VM->Quickslots[0].Count, Inventory->CountByItemId(Heal));
			}
		}
	}
	TestEqual(TEXT("Absent camera safely returns zero"), NewObject<UPDRaidHUDViewModel>()->GetCameraYaw(), 0.f);
	auto* Guest = World->SpawnActor<APDPlayerState>();
	Guest->SetPlayerName(TEXT("Guest"));
	State->PlayerArray.AddUnique(Guest);
	VM->SetMemberStatus(Guest, EPDRaidHUDMemberStatus::Disconnected);
	State->PlayerArray.Remove(Guest);
	VM->Refresh();
	TestTrue(TEXT("Disconnected member keeps its HUD slot"), VM->Members.ContainsByPredicate([](const auto& M) { return M.Status == EPDRaidHUDMemberStatus::Disconnected; }));
	VM->SetRaidEndServerTime(State->GetServerWorldTimeSeconds() + 768.);
	TestEqual(TEXT("Raid clock uses server time"), VM->GetRemainingSeconds(), 768);
	TArray<FPDRaidHUDExtraction> Points;
	auto& Exit = Points.AddDefaulted_GetRef(); Exit.Id = TEXT("West"); Exit.Name = FText::FromString(TEXT("West checkpoint"));
	VM->SetExtractionPoints(Points);
	VM->SelectedExtraction = Exit.Id;
	const auto HUDClass = GetDefault<UPDUISettings>()->RaidHUDClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Configured editable HUD asset loads"), HUDClass)) return false;
	auto* Screen = CreateWidget<UPDRaidHUDWidget>(Instance, HUDClass);
	Screen->AddToRoot();
	const auto SlateWidget = Screen->TakeWidget();
	Screen->RefreshReticle(1.5f, 1.f / 60.f);
	const float OpeningSpread = Screen->DisplayedReticleSpread;
	TestTrue(TEXT("Crosshair opens over time"), OpeningSpread > 0.f && OpeningSpread < 1.5f);
	Screen->RefreshReticle(0.f, 1.f / 60.f);
	TestTrue(TEXT("Crosshair eases back towards the authored positions"),
		Screen->DisplayedReticleSpread > 0.f && Screen->DisplayedReticleSpread < OpeningSpread);
	Screen->RefreshReticle(0.f, 1.f);
	TestEqual(TEXT("A settled crosshair returns to its authored positions"), Screen->DisplayedReticleSpread, 0.f);
	const auto* HUDSettings = GetDefault<UPDHUDSettings>();
	TestTrue(TEXT("The configured shotgun uses a circular reticle"), HUDSettings->CircularReticleWeapons.Contains(
		FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Weapon.Shotgun"))));
	TestFalse(TEXT("The configured pistol keeps the four crosshair arms"), HUDSettings->CircularReticleWeapons.Contains(
		FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Weapon.Pistol"))));
	auto* CrossArm = Screen->GetWidgetFromName(TEXT("Cross_0"));
	auto* Circle = Cast<UImage>(Screen->GetWidgetFromName(TEXT("Image_ShotgunReticle")));
	if (TestNotNull(TEXT("The HUD has the authored crosshair"), CrossArm) &&
		TestNotNull(TEXT("The HUD has an authored shotgun circle"), Circle))
	{
		TestTrue(TEXT("The circle and crosshair share their layout"), Circle->GetParent() == CrossArm->GetParent());
		TestFalse(TEXT("The shotgun circle starts hidden"), Circle->IsVisible());
		const ESlateVisibility AuthoredVisibility = CrossArm->GetVisibility();
		if (auto* CircleSlot = Cast<UCanvasPanelSlot>(Circle->Slot); TestNotNull(TEXT("The circle has a canvas slot"), CircleSlot))
		{
			const FVector2D Center(0.5, 0.5);
			const FAnchors Anchors = CircleSlot->GetAnchors();
			TestTrue(TEXT("The circle is anchored and aligned to the crosshair center"),
				Anchors.Minimum == Center && Anchors.Maximum == Center && CircleSlot->GetAlignment() == Center &&
				CircleSlot->GetPosition().IsZero());
			const FVector2D AuthoredSize = CircleSlot->GetSize();
			Screen->RefreshReticle(5.f, 1.f / 60.f, true);
			TestEqual(TEXT("Showing the shotgun circle preserves its authored size"), CircleSlot->GetSize(), AuthoredSize);
			Screen->RefreshReticle(10.f, 1.f / 60.f, true);
			TestEqual(TEXT("Spread changes preserve the shotgun circle size"), CircleSlot->GetSize(), AuthoredSize);
		}
		TestTrue(TEXT("Changing to a shotgun shows a circle"), Circle->IsVisible());
		TestFalse(TEXT("The crosshair arms are hidden while the circle is shown"), CrossArm->IsVisible());
		Screen->RefreshReticle(0.f, 1.f / 60.f);
		TestFalse(TEXT("Changing back hides the ring"), Circle->IsVisible());
		TestEqual(TEXT("Changing back restores authored crosshair visibility"), CrossArm->GetVisibility(), AuthoredVisibility);
		TestEqual(TEXT("A different weapon does not inherit shotgun spread"), Screen->DisplayedReticleSpread, 0.f);
	}
	if (Screen->ViewModel) Screen->ViewModel->OnConfirmedHit.Remove(Screen->HitFeedbackHandle);
	Screen->ViewModel = VM;
	Screen->HitFeedbackHandle = VM->OnConfirmedHit.AddUObject(Screen, &UPDRaidHUDWidget::HandleConfirmedHit);
	Screen->HitSoundVolume = 0.f;
	Screen->KillSoundVolume = 0.f;
	const auto SpectatingGeometry = FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform());
	PC->ChangeState(NAME_Spectating);
	auto* AuthoredSpectating=Screen->GetWidgetFromName(TEXT("Group_Spectating"));
	TestNotNull(TEXT("Spectating surface exists in the saved HUD before entering spectating"),AuthoredSpectating);
	const auto SpectatingFont=CastChecked<UTextBlock>(Screen->GetWidgetFromName(TEXT("Text_SpectatingTarget")))->GetFont();
	Screen->RefreshVisuals(*VM, SpectatingGeometry, false, 0.f);
	TestEqual(TEXT("Entering spectating reuses the authored group"),Screen->GetWidgetFromName(TEXT("Group_Spectating")),AuthoredSpectating);
	TestTrue(TEXT("Spectating text retains its authored font"),CastChecked<UTextBlock>(Screen->GetWidgetFromName(TEXT("Text_SpectatingTarget")))->GetFont()==SpectatingFont);
	auto& SpectatorParticipants = const_cast<TArray<FPDRaidParticipant>&>(State->GetRaidParticipants());
	FPDRaidParticipant SpectatorSelf;
	SpectatorSelf.PlayerState = PS;
	SpectatorSelf.State = EPDRaidParticipantState::Extracted;
	FPDRaidParticipant Teammate;
	Teammate.PlayerState = Guest;
	SpectatorParticipants = { SpectatorSelf, Teammate };
	Screen->RefreshVisuals(*VM, SpectatingGeometry, false, 0.f);
	TestTrue(TEXT("A spectator keeps the target controls while a teammate remains"),
		AuthoredSpectating->GetVisibility() != ESlateVisibility::Collapsed);
	SpectatorParticipants[1].State = EPDRaidParticipantState::Extracted;
	Screen->RefreshVisuals(*VM, SpectatingGeometry, false, 0.f);
	TestTrue(TEXT("All extracted hides spectator waiting and target controls"),
		AuthoredSpectating->GetVisibility() == ESlateVisibility::Collapsed);
	SpectatorParticipants[0].State = EPDRaidParticipantState::Extracting;
	Screen->RefreshVisuals(*VM, SpectatingGeometry, false, 0.f);
	TestTrue(TEXT("A late self extraction update cannot become a teammate to spectate"),
		AuthoredSpectating->GetVisibility() == ESlateVisibility::Collapsed);
	SpectatorParticipants[1].State = EPDRaidParticipantState::Failed;
	Screen->RefreshVisuals(*VM, SpectatingGeometry, false, 0.f);
	TestTrue(TEXT("A dead teammate does not show spectator waiting for the finisher"),
		AuthoredSpectating->GetVisibility() == ESlateVisibility::Collapsed);
	SpectatorParticipants.Reset();
	auto* NativeHUD=CreateWidget<UPDRaidHUDWidget>(Instance,UPDRaidHUDWidget::StaticClass());const auto NativeSlate=NativeHUD->TakeWidget();
	TestNotNull(TEXT("The used native compatibility path also installs the authored spectating group"),NativeHUD->GetWidgetFromName(TEXT("Group_Spectating")));
	for (auto* HUD : { Screen, NativeHUD })
	{
		auto* WeaponSlot = Cast<UUserWidget>(HUD->GetWidgetFromName(TEXT("Weapon_0")));
		const auto* Frame = WeaponSlot ? Cast<UBorder>(WeaponSlot->GetWidgetFromName(TEXT("Frame_Selected"))) : nullptr;
		if (TestNotNull(TEXT("The HUD retains its authored weapon selection frame"), Frame))
		{
			const FLinearColor Actual = Frame->Background.OutlineSettings.Color.GetSpecifiedColor();
			const FLinearColor Shared = FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::SelectionOutline, FLinearColor::Transparent);
			TestTrue(TEXT("The embedded frame uses the project's shared selection outline"), Actual.Equals(Shared.CopyWithNewOpacity(Actual.A)));
		}
	}
	auto* ItemsGroup = Screen->GetWidgetFromName(TEXT("Group_Items"));
	auto* ItemsShade = Screen->GetWidgetFromName(TEXT("Adaptive_Items"));
	TestNotNull(TEXT("The authored item contrast layer exists"), ItemsShade);
	TestTrue(TEXT("Spectating collapses the whole item group including its shade and ammo"), ItemsGroup && ItemsGroup->GetVisibility() == ESlateVisibility::Collapsed);
	TestTrue(TEXT("The contrast layer shares the hidden item ancestor"), ItemsGroup && ItemsShade && ItemsShade->IsChildOf(ItemsGroup));
	PC->ChangeState(NAME_Playing);
	Screen->RefreshVisuals(*VM, SpectatingGeometry, false, 0.f);
	TestTrue(TEXT("Leaving spectating restores the complete item group"), ItemsGroup && ItemsGroup->GetVisibility() != ESlateVisibility::Collapsed);
	// Exercise the existing local death-message route, including downed and foreign kills.
	auto* KillTarget = World->SpawnActor<APDRangedEnemy>();
	FPDLifeStateChangedMessage KillMessage;
	KillMessage.Character = KillTarget;
	KillMessage.Instigator = PS;
	KillMessage.NewState = EPDLifeState::Downed;
	auto& Messages = UGameplayMessageSubsystem::Get(Instance);
	Messages.BroadcastMessage(TAG_PD_Message_Character_LifeStateChanged, KillMessage);
	TestEqual(TEXT("Downed never produces a kill cue"), Screen->KillFeedbackRemaining, 0.f);
	KillMessage.NewState = EPDLifeState::Dead;
	KillMessage.Instigator = KillTarget;
	Messages.BroadcastMessage(TAG_PD_Message_Character_LifeStateChanged, KillMessage);
	TestEqual(TEXT("Another instigator's death result is ignored"), Screen->KillFeedbackRemaining, 0.f);
	KillMessage.Instigator = PS;
	KillMessage.PreviousState = EPDLifeState::Downed;
	Messages.BroadcastMessage(TAG_PD_Message_Character_LifeStateChanged, KillMessage);
	TestEqual(TEXT("Confirmed local death uses the WBP kill duration"), Screen->KillFeedbackRemaining, Screen->KillFeedbackDuration);
	TestTrue(TEXT("The authored kill cue is enabled"), Screen->KillFeedbackRemaining > 0.f);
	const auto KillGeometry = FGeometry::MakeRoot(FVector2D(1280, 720), FSlateLayoutTransform());
	Screen->KillFeedbackRemaining = Screen->KillFeedbackDuration * .5f;
	Screen->RefreshCombat(*VM, KillGeometry, 1.f, false);
	const auto* KillWidget = Cast<UUserWidget>(Screen->GetWidgetFromName(TEXT("Hit_Kill")));
	auto* Burst = KillWidget ? Cast<UImage>(KillWidget->GetWidgetFromName(TEXT("Image_KillBurst"))) : nullptr;
	auto* BurstMaterial = Burst ? Burst->GetDynamicMaterial() : nullptr;
	if (TestNotNull(TEXT("The kill ring uses its authored material"), BurstMaterial))
		TestEqual(TEXT("The kill countdown drives the ring's fracture progress"), BurstMaterial->K2_GetScalarParameterValue(TEXT("KillProgress")), .5f);
	Screen->KillFeedbackRemaining = .1f;
	KillMessage.PreviousState = EPDLifeState::Dead;
	Messages.BroadcastMessage(TAG_PD_Message_Character_LifeStateChanged, KillMessage);
	TestEqual(TEXT("A repeated dead state does not restart the cue"), Screen->KillFeedbackRemaining, .1f);
	VM->NotifyConfirmedHit(EPDHitMarkerKind::Penetrated, 1.f, FVector::ZeroVector, true);
	TestEqual(TEXT("Later hits do not erase the independent kill cue"), Screen->KillFeedbackRemaining, .1f);
	Screen->KillFeedbackRemaining = 0.f;
	VM->NotifyConfirmedHit(EPDHitMarkerKind::Penetrated, 1.f, FVector::ZeroVector, true);
	TestEqual(TEXT("Health depletion alone cannot start a kill cue"), Screen->KillFeedbackRemaining, 0.f);
	VM->HitFeedbackRemaining = 0.f;
	KillTarget->Destroy();
	// A remote PlayerState can be relevant before its pawn, including in the camp.
	auto* Remote = World->SpawnActor<APDPlayerState>();
	Remote->SetPlayerId(987);
	State->PlayerArray.AddUnique(Remote);
	VM->Refresh();
	const auto* RemoteRow = VM->Members.FindByPredicate([Remote](const auto& M) { return M.PlayerState == Remote; });
	if (TestNotNull(TEXT("Remote member exists without a replicated pawn"), RemoteRow))
		TestEqual(TEXT("Replicated positive health is not shown as unknown"), RemoteRow->Status, EPDRaidHUDMemberStatus::Alive);
	auto* Camp = World->SpawnActor<AGameStateBase>();
	Camp->PlayerArray.AddUnique(Remote);
	World->SetGameState(Camp);
	VM->Refresh();
	Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), 0.f);
	TestTrue(TEXT("Camp keeps the team health rows visible"), Screen->GetWidgetFromName(TEXT("Size_Member_0"))->IsVisible());
	auto* TeamRow = Cast<UUserWidget>(Screen->GetWidgetFromName(TEXT("Member_0")));
	auto* TeamHealth = TeamRow ? Cast<UTextBlock>(TeamRow->GetWidgetFromName(TEXT("Text_Health"))) : nullptr;
	auto* TeamBar = TeamRow ? Cast<UProgressBar>(TeamRow->GetWidgetFromName(TEXT("Bar_Health"))) : nullptr;
	if (TestNotNull(TEXT("Team health label"), TeamHealth) && TestNotNull(TEXT("Team health bar"), TeamBar) && VM->Members.IsValidIndex(0))
	{
		const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(1280, 720), FSlateLayoutTransform());
		FPDRaidHUDMember& Member = VM->Members[0];
		Member.Status = EPDRaidHUDMemberStatus::Alive;
		Member.MaxHealth = 100.f;
		Member.Health = 61.25f;
		Screen->RefreshVisuals(*VM, Geometry);
		const FText FirstHealth = TeamHealth->GetText();
		Member.Health = 61.75f;
		Screen->RefreshVisuals(*VM, Geometry);
		TestTrue(TEXT("Unchanged rounded health retains its existing text"), TeamHealth->GetText().IdenticalTo(FirstHealth));
		TestTrue(TEXT("Health bar still reflects fractional health changes"), FMath::IsNearlyEqual(TeamBar->GetPercent(), .6175f));
		Member.Health = 60.f;
		Screen->RefreshVisuals(*VM, Geometry);
		TestEqual(TEXT("The health label updates when its displayed value changes"), TeamHealth->GetText().ToString(),
			FText::Format(UPDRaidHUDViewModel::Text(TEXT("Health.Format")), FText::AsNumber(60), FText::AsNumber(100)).ToString());
	}
	World->SetGameState(State);
	// Populate the existing replicated result fixture; no gameplay transition is executed here.
	auto& Results = const_cast<TArray<FPDRaidParticipant>&>(State->GetRaidParticipants());
	auto& SelfResult = Results.AddDefaulted_GetRef();
	SelfResult.PlayerState = PS;
	SelfResult.State = EPDRaidParticipantState::Extracted;
	VM->Refresh();
	TestEqual(TEXT("Self HUD reads the confirmed extracted result"), VM->SelfStatus, EPDRaidHUDMemberStatus::Extracted);
	Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), 0.f);
	auto* FinishedSelf = Cast<UUserWidget>(Screen->GetWidgetFromName(TEXT("Member_Self")));
	TestTrue(TEXT("Extracted self no longer shows a live health number"), CastChecked<UTextBlock>(FinishedSelf->GetWidgetFromName(TEXT("Text_Health")))->GetText().IsEmpty());
	TestEqual(TEXT("Self status explicitly says extracted"), CastChecked<UTextBlock>(FinishedSelf->GetWidgetFromName(TEXT("Text_Status")))->GetText().ToString(), UPDRaidHUDViewModel::Text(TEXT("Member.Extracted")).ToString());
	Results.Reset();
	State->PlayerArray.Remove(Remote);
	Remote->Destroy();
	VM->HandleWorldChanged();
	// 디자이너에서 바꾼 배치·글꼴·퀵슬롯 크기가 데이터 갱신 뒤에도 유지되어야 한다.
	auto* PlayerGroup = Screen->GetWidgetFromName(TEXT("Group_Players"));
	auto* GroupSlot = PlayerGroup ? Cast<UCanvasPanelSlot>(PlayerGroup->Slot) : nullptr;
	auto* SelfRow = Cast<UUserWidget>(Screen->GetWidgetFromName(TEXT("Member_Self")));
	auto* NameLabel = SelfRow ? Cast<UTextBlock>(SelfRow->GetWidgetFromName(TEXT("Text_Name"))) : nullptr;
	auto* QuickSize = Cast<USizeBox>(Screen->GetWidgetFromName(TEXT("Size_Quick_0")));
	TestNotNull(TEXT("Player group is an editable Canvas child"), GroupSlot);
	TestNotNull(TEXT("Member name is an editable TextBlock"), NameLabel);
	TestNotNull(TEXT("Quickslot has an editable SizeBox"), QuickSize);
	FVector2D OriginalPosition = FVector2D::ZeroVector;
	FSlateFontInfo OriginalFont;
	float OriginalWidth = 0.f;
	if (GroupSlot) { OriginalPosition = GroupSlot->GetPosition(); GroupSlot->SetPosition(FVector2D(42.f, -24.f)); }
	if (NameLabel) { OriginalFont = NameLabel->GetFont(); auto EditedFont = OriginalFont; EditedFont.Size = 23; NameLabel->SetFont(EditedFont); }
	if (QuickSize) { OriginalWidth = QuickSize->GetWidthOverride(); QuickSize->SetWidthOverride(104.f); }
	auto* WeaponSize = Cast<USizeBox>(Screen->GetWidgetFromName(TEXT("Size_Weapon_1")));
	TestNotNull(TEXT("Weapon keeps an authored SizeBox"), WeaponSize);
	const FVector2D WeaponDimensions = WeaponSize ? FVector2D(WeaponSize->GetWidthOverride(), WeaponSize->GetHeightOverride()) : FVector2D::ZeroVector;
	TestEqual(TEXT("Weapon frame is the same square as the original quickslot"), WeaponDimensions, FVector2D(OriginalWidth, OriginalWidth));
	Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), .19f);
	if (WeaponSize) TestEqual(TEXT("Weapon selection never resizes the authored frame"), FVector2D(WeaponSize->GetWidthOverride(), WeaponSize->GetHeightOverride()), WeaponDimensions);
	Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), .21f);
	if (WeaponSize) TestEqual(TEXT("Weapon frame stays fixed after the selection settles"), FVector2D(WeaponSize->GetWidthOverride(), WeaponSize->GetHeightOverride()), WeaponDimensions);
	if (GroupSlot) { TestTrue(TEXT("Gameplay refresh preserves Designer position"), GroupSlot->GetPosition().Equals(FVector2D(42.f, -24.f))); GroupSlot->SetPosition(OriginalPosition); }
	if (NameLabel) { TestEqual(TEXT("Gameplay refresh preserves Designer font"), NameLabel->GetFont().Size, 23.f); NameLabel->SetFont(OriginalFont); }
	if (QuickSize) { TestEqual(TEXT("Gameplay refresh preserves Designer slot width"), QuickSize->GetWidthOverride(), 104.f); QuickSize->SetWidthOverride(OriginalWidth); }
	auto* PoseData = NewObject<UPDRaidHUDViewModel>(Screen);
	PoseData->Weapons = VM->Weapons;
	PoseData->Quickslots = VM->Quickslots;
	if (auto* Pistol = LoadObject<UPDItemDefinition>(nullptr, TEXT("/Game/PADO/Item/Definition/DA_Item_Pistol.DA_Item_Pistol")))
	{
		PoseData->Weapons[1].ItemId = Pistol->ItemId;
		PoseData->Weapons[1].Icon = Pistol->Icon;
		PoseData->Weapons[1].Name = Pistol->DisplayName;
	}
	PoseData->SelectedWeapon = 0;
	PoseData->SelectedQuickslot = INDEX_NONE;
	PoseData->bHasMagazine = true;
	PoseData->LoadedAmmo = 7;
	PoseData->ReserveAmmo = 30;
	PoseData->LoadedAmmoId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Advanced"));
	PoseData->CandidateAmmo = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Ammo.Rifle.Basic"));
	Screen->UpdateWeaponStack(*PoseData, 0.f, true);
	auto* FirstWeapon = Screen->GetWidgetFromName(TEXT("Size_Weapon_0"));
	auto* SecondWeapon = Screen->GetWidgetFromName(TEXT("Size_Weapon_1"));
	auto* FrontPose = Screen->GetWidgetFromName(TEXT("WeaponStackFront"));
	auto* BackPose = Screen->GetWidgetFromName(TEXT("WeaponStackBack"));
	if (!TestNotNull(TEXT("Authored front weapon pose exists"), FrontPose) || !TestNotNull(TEXT("Authored rear weapon pose exists"), BackPose)) return false;
	TestTrue(TEXT("Selected weapon starts at the authored front scale"), FirstWeapon->GetRenderTransform().Scale.Equals(FrontPose->GetRenderTransform().Scale));
	TestTrue(TEXT("Other weapon uses the authored rear scale"), SecondWeapon->GetRenderTransform().Scale.Equals(BackPose->GetRenderTransform().Scale));
	const FVector2D BeforeSwap = FirstWeapon->GetRenderTransform().Translation;
	PoseData->SelectedWeapon = 1;
	Screen->UpdateWeaponStack(*PoseData, 0.f, false);
	TestTrue(TEXT("Starting a swap never jumps position"), FirstWeapon->GetRenderTransform().Translation.Equals(BeforeSwap));
	Screen->UpdateWeaponStack(*PoseData, Screen->WeaponSwapDuration * .4f, false);
	TestTrue(TEXT("Swap interpolates instead of snapping"), Screen->WeaponDepth[0] > 0.f && Screen->WeaponDepth[0] < 1.f);
	const FVector2D Interrupted = FirstWeapon->GetRenderTransform().Translation;
	PoseData->SelectedWeapon = 0;
	Screen->UpdateWeaponStack(*PoseData, 0.f, false);
	TestTrue(TEXT("Rapid reversal continues from the current pose"), FirstWeapon->GetRenderTransform().Translation.Equals(Interrupted));
	Screen->UpdateWeaponStack(*PoseData, Screen->WeaponSwapDuration, false);
	TestEqual(TEXT("Returning weapon settles fully in front"), Screen->WeaponDepth[0], 0.f);
	PoseData->SelectedWeapon = 1;
	Screen->UpdateWeaponStack(*PoseData, Screen->WeaponSwapDuration, false);
	TestTrue(TEXT("Selected weapon is painted in front after swapping"), CastChecked<UCanvasPanelSlot>(SecondWeapon->Slot)->GetZOrder() > CastChecked<UCanvasPanelSlot>(FirstWeapon->Slot)->GetZOrder());
	TestEqual(TEXT("Rear appearance never changes the slot layout dimensions"), FVector2D(WeaponSize->GetWidthOverride(), WeaponSize->GetHeightOverride()), WeaponDimensions);
	const FGeometry PreviewGeometry = FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform());
	const FVector2D AuthoredAmmoPosition = CastChecked<UCanvasPanelSlot>(Screen->GetWidgetFromName(TEXT("Ammo_Area"))->Slot)->GetPosition();
	Screen->RefreshVisuals(*PoseData, PreviewGeometry);
	auto* AmmoIcon = CastChecked<UImage>(Screen->GetWidgetFromName(TEXT("Image_Bullet")));
	TestTrue(TEXT("The normal ammo icon uses loaded ammo grade, not the list candidate"), AmmoIcon->GetColorAndOpacity().Equals(Screen->AmmoGradeColors[3]));
	const auto* AmmoAnchor = CastChecked<UCanvasPanelSlot>(Screen->GetWidgetFromName(TEXT("Ammo_Area"))->Slot);
	const auto* FrontAnchor = CastChecked<UCanvasPanelSlot>(FrontPose->Slot);
	TestTrue(TEXT("Viewport refresh preserves the WBP-authored ammo position"), AmmoAnchor->GetPosition().Equals(AuthoredAmmoPosition));
	TestTrue(TEXT("Compact ammo ends before the front weapon"), AmmoAnchor->GetPosition().X < FrontAnchor->GetPosition().X);
	TestEqual(TEXT("Ammo bottom aligns with the weapon bottom"), AmmoAnchor->GetPosition().Y, FrontAnchor->GetPosition().Y + WeaponDimensions.Y);
	TestEqual(TEXT("Ammo row uses bottom anchoring"), AmmoAnchor->GetAlignment().Y, 1.0);
	TestTrue(TEXT("Compact ammo remains above the quickslot row"), AmmoAnchor->GetPosition().Y < -96.f);
	if (FApp::CanEverRender())
	{
		const FString MotionDirectory = FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD/WeaponStack");
		IFileManager::Get().MakeDirectory(*MotionDirectory, true);
		FWidgetRenderer MotionRenderer(false);
		UPDRaidHUDViewModel* LiveModel = Screen->ViewModel;
		Screen->ViewModel = nullptr;
		PoseData->SelectedWeapon = 0;
		Screen->UpdateWeaponStack(*PoseData, 0.f, true);
		for (int32 Frame = 0; Frame <= 24; ++Frame)
		{
			if (Frame == 1) PoseData->SelectedWeapon = 1;
			if (Frame == 13) PoseData->SelectedWeapon = 0;
			Screen->RefreshVisuals(*PoseData, PreviewGeometry, false, Frame == 0 ? 0.f : Screen->WeaponSwapDuration / 12.f);
			MotionRenderer.DrawWidget(SlateWidget, FVector2D(1280,720));
			if (auto* Target = MotionRenderer.DrawWidget(SlateWidget, FVector2D(1280,720)))
			{
				FImage Image;
				if (FImageUtils::GetRenderTargetImage(Target, Image))
				{
					if (Image.Format == ERawImageFormat::BGRA8)
					{
						for (FColor& Pixel : Image.AsBGRA8()) Pixel = FLinearColor(Pixel.R/255.f, Pixel.G/255.f, Pixel.B/255.f, Pixel.A/255.f).ToFColorSRGB();
						Image.GammaSpace = EGammaSpace::sRGB;
					}
					TArray64<uint8> Bytes;
					FImageUtils::CompressImage(Bytes, TEXT("PNG"), Image);
					TestTrue(TEXT("Weapon swap frame saved"), FFileHelper::SaveArrayToFile(Bytes, *(MotionDirectory / FString::Printf(TEXT("Frame_%02d.png"),Frame))));
				}
			}
		}
		TestEqual(TEXT("Animated sequence returns weapon one to front"), Screen->WeaponDepth[0], 0.f);
		Screen->ViewModel = LiveModel;
	}
	Screen->RefreshVisuals(*VM, PreviewGeometry);
	const float LiveHealth = VM->Health;
	Screen->PreviewState = EPDRaidHUDPreview::Downed;
	Screen->RefreshDesignerPreview();
	TestEqual(TEXT("Designer samples never change live health"), VM->Health, LiveHealth);
	for (const float Yaw : {0.f, 90.f, 157.f, 359.f})
	{
		Screen->PreviewYaw = Yaw;
		Screen->RefreshDesignerPreview();
		for (int32 I = 0; I < 8; ++I)
		{
			auto* Tick = Cast<UUserWidget>(Screen->GetWidgetFromName(*FString::Printf(TEXT("Tick_%d"), I)));
			if (!TestNotNull(TEXT("Compass tick exists across north wrap"), Tick)) continue;
			const int32 Degree = ((FMath::FloorToInt(Yaw / 15.f) - 3 + I) * 15 % 360 + 360) % 360;
			const auto* Number = Tick->GetWidgetFromName(TEXT("Text_Number"));
			TestEqual(TEXT("Only non-cardinal 30-degree ticks carry numbers"), Number->IsVisible(), Degree % 30 == 0 && Degree % 90 != 0);
		}
	}
	TestFalse(TEXT("Compass has no duplicate heading readout"), Screen->GetWidgetFromName(TEXT("Text_Heading"))->IsVisible());
	if (NameLabel)
	{
		TestEqual(TEXT("HUD text has no black font outline"), NameLabel->GetFont().OutlineSettings.OutlineSize, 0);
		TestTrue(TEXT("HUD text has no offset drop shadow"), NameLabel->GetShadowOffset().IsNearlyZero());
	}
	Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), 0.f);
	TestTrue(TEXT("HUD retains gameplay input"), Screen->GetDesiredInputConfig()->GetInputMode() == ECommonInputMode::Game);
	TestNotNull(TEXT("String table is referenced for cooking"), Screen->TextTable.Get());
	if (FApp::CanEverRender())
	{
		FWidgetRenderer Renderer(false);
		for (const auto DrawSize : { FVector2D(1920,1080), FVector2D(1600,900), FVector2D(1280,720), FVector2D(1024,768), FVector2D(2560,1080) })
		{
			Renderer.DrawWidget(SlateWidget, DrawSize); Renderer.DrawWidget(SlateWidget, DrawSize);
			auto* Target = Renderer.DrawWidget(SlateWidget, DrawSize);
			if (!Target) { AddInfo(TEXT("Rendering unavailable; image check skipped.")); break; }
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
			{
				const FString Path = FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD") /
					FString::Printf(TEXT("HUD_%dx%d.png"), int32(DrawSize.X), int32(DrawSize.Y));
				TestTrue(TEXT("Rendered HUD saved"), FFileHelper::SaveArrayToFile(Bytes, *Path));
			}
		}
		VM->ToggleAmmoList();
		Screen->RefreshVisuals(*VM, PreviewGeometry);
		const FGameplayTag LoadedBeforeBrowsing = VM->LoadedAmmoId;
		const int32 RevisionBeforeBrowsing = Inventory->GetRevision();
		TestTrue(TEXT("HUD uses the shared selection role for focused ammo"), Screen->AmmoFocusedColorRole == EPDUIChromeColor::SelectionOutline);
		const FLinearColor FocusedInk = FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::SelectionOutline, FLinearColor::Transparent);
		const FLinearColor NormalInk = FPDUIChromeBindings::ResolveColor(EPDUIChromeColor::Text, FLinearColor::Transparent);
		for (int32 I = 0; I < VM->AmmoChoices.Num(); ++I)
		{
			auto* Row = CastChecked<UUserWidget>(Screen->GetWidgetFromName(*FString::Printf(TEXT("AmmoRow_%d"), I)));
			auto* Name = CastChecked<UTextBlock>(Row->GetWidgetFromName(TEXT("Text_Name")));
			const bool bFocused = VM->AmmoChoices[I].ItemId == VM->CandidateAmmo;
			TestTrue(TEXT("Candidate text color follows focus, never ammo grade"), Name->GetColorAndOpacity().GetSpecifiedColor().Equals(bFocused ? FocusedInk : NormalInk));
			TestTrue(TEXT("Loaded ammo is marked by a pictogram"), Row->GetWidgetFromName(TEXT("Image_Loaded"))->IsVisible() == (VM->AmmoChoices[I].ItemId == LoadedBeforeBrowsing));
			TestTrue(TEXT("The old loaded label is empty"), CastChecked<UTextBlock>(Row->GetWidgetFromName(TEXT("Text_Status")))->GetText().IsEmpty());
		}
		Renderer.DrawWidget(SlateWidget, FVector2D(1280,720)); Renderer.DrawWidget(SlateWidget, FVector2D(1280,720));
		if (auto* Target = Renderer.DrawWidget(SlateWidget, FVector2D(1280,720)))
		{
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
				TestTrue(TEXT("Ammo choice rendering saved"), FFileHelper::SaveArrayToFile(Bytes, *(FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD/HUD_AmmoList.png"))));
		}
		VM->CycleAmmo(1);
		Screen->RefreshVisuals(*VM, PreviewGeometry);
		const int32 FocusedIndex = VM->AmmoChoices.IndexOfByPredicate([VM](const auto& Choice) { return Choice.ItemId == VM->CandidateAmmo; });
		auto* FocusedRow = CastChecked<UUserWidget>(Screen->GetWidgetFromName(*FString::Printf(TEXT("AmmoRow_%d"), FocusedIndex)));
		TestTrue(TEXT("Browsing to advanced ammo uses the same focus color"), CastChecked<UTextBlock>(FocusedRow->GetWidgetFromName(TEXT("Text_Name")))->GetColorAndOpacity().GetSpecifiedColor().Equals(FocusedInk));
		TestEqual(TEXT("Browsing never changes the loaded ammo"), VM->LoadedAmmoId, LoadedBeforeBrowsing);
		TestEqual(TEXT("Browsing appearance never changes inventory data"), Inventory->GetRevision(), RevisionBeforeBrowsing);
		auto* FocusMaterial = CastChecked<UBorder>(FocusedRow->GetWidgetFromName(TEXT("Selection")))->GetDynamicMaterial();
		if (!TestNotNull(TEXT("Focus uses its authored corner material"), FocusMaterial)) return false;
		const float StartedAt = FocusMaterial->K2_GetScalarParameterValue(TEXT("StartedAt"));
		Screen->RefreshVisuals(*VM, PreviewGeometry);
		TestEqual(TEXT("Stable focus never restarts the material sweep"), FocusMaterial->K2_GetScalarParameterValue(TEXT("StartedAt")), StartedAt);
		Renderer.DrawWidget(SlateWidget, FVector2D(1280,720));
		if (auto* Target = Renderer.DrawWidget(SlateWidget, FVector2D(1280,720)))
		{
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
				TestTrue(TEXT("Advanced candidate rendering saved"), FFileHelper::SaveArrayToFile(Bytes, *(FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD/HUD_AmmoCandidate.png"))));
		}
		// 거점처럼 일반 GameState를 쓰는 월드에서도 공통 HUD가 그려지는지 확인한다.
		World->SetGameState(World->SpawnActor<AGameStateBase>());
		VM->CancelLists();
		if (auto* Target = Renderer.DrawWidget(SlateWidget, FVector2D(1280,720)))
		{
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
				TestTrue(TEXT("Base HUD rendering saved"), FFileHelper::SaveArrayToFile(Bytes, *(FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD/HUD_Base.png"))));
		}
	}
	// 진행 게이지와 기절 체력은 실제 ASC·체력 컴포넌트 상태를 읽는다.
	const auto SavePNG = [this, &SlateWidget](const TCHAR* FileName)
	{
		if (!FApp::CanEverRender()) return;
		FWidgetRenderer StateRenderer(false);
		if (auto* Target = StateRenderer.DrawWidget(SlateWidget, FVector2D(1600,900)))
		{
			FBufferArchive Bytes;
			if (FImageUtils::ExportRenderTarget2DAsPNG(Target, Bytes))
				TestTrue(FString::Printf(TEXT("%s saved"), FileName), FFileHelper::SaveArrayToFile(Bytes, *(FPaths::ProjectSavedDir() / TEXT("Automation/RaidHUD") / FileName)));
		}
	};
	// 탈출 대기는 레이드 GameState가 복제한 내 참가자 상태와 서버 시각으로 계산한다.
	if (FArrayProperty* ParticipantsProperty = FindFProperty<FArrayProperty>(APDRaidGameState::StaticClass(), TEXT("RaidParticipants")))
	{
		World->SetGameState(State);
		auto& Participants = *ParticipantsProperty->ContainerPtrToValuePtr<TArray<FPDRaidParticipant>>(State);
		FPDRaidParticipant& Self = Participants.AddDefaulted_GetRef();
		Self.PlayerState = PS;
		Self.State = EPDRaidParticipantState::Extracting;
		Self.ExtractionId = TEXT("Exit_01");
		Self.ExtractionDurationSeconds = 5.f;
		Self.ExtractionEndServerTime = State->GetServerWorldTimeSeconds() + 3.2;
		VM->RefreshExtraction();
		TestTrue(TEXT("Extraction countdown appears inside the exit"), VM->bExtracting);
		TestEqual(TEXT("Remaining extraction time uses server time"), VM->ExtractionRemaining, 3.2f, .05f);
		SavePNG(TEXT("HUD_Extraction.png"));
		Self.ExtractionEndServerTime = State->GetServerWorldTimeSeconds() - 1.0;
		VM->RefreshExtraction();
		TestEqual(TEXT("Overdue extraction waits at zero for the server"), VM->ExtractionRemaining, 0.f);
		Self.State = EPDRaidParticipantState::Active;
		VM->RefreshExtraction();
		TestFalse(TEXT("Leaving the exit hides the countdown"), VM->bExtracting);

		// 동료 칸은 서버가 확정한 레이드 결과를 따른다. 명단에서 사라지면 마지막 이름으로 연결 끊김을 남긴다.
		auto* Mate = World->SpawnActor<APDPlayerState>();
		Mate->SetPlayerName(TEXT("Mate"));
		State->PlayerArray.AddUnique(Mate);
		FPDRaidParticipant& MateResult = Participants.AddDefaulted_GetRef();
		MateResult.PlayerState = Mate;
		MateResult.State = EPDRaidParticipantState::Extracting;
		const auto MateStatus = [&VM, Mate]()
		{
			VM->Refresh();
			const FPDRaidHUDMember* Found = VM->Members.FindByPredicate([Mate](const FPDRaidHUDMember& M) { return M.PlayerState == Mate; });
			return Found ? Found->Status : EPDRaidHUDMemberStatus::Unknown;
		};
		TestTrue(TEXT("Extracting teammate"), MateStatus() == EPDRaidHUDMemberStatus::Extracting);
		Participants.Last().State = EPDRaidParticipantState::Failed;
		Participants.Last().bLeaving = true;
		TestTrue(TEXT("Teammate who left is shown as left"), MateStatus() == EPDRaidHUDMemberStatus::Left);
		Participants.Last().bLeaving = false;
		TestTrue(TEXT("Failed teammate without leaving is dead"), MateStatus() == EPDRaidHUDMemberStatus::Dead);
		State->PlayerArray.Remove(Mate);
		Participants.Pop();
		TestTrue(TEXT("Teammate removed from the roster keeps a disconnected slot"), MateStatus() == EPDRaidHUDMemberStatus::Disconnected);
		Participants.Reset();

		// 맵 이동 중 같은 사람의 PlayerState가 새로 만들어져도(PlayerId 유지) 한 칸만 보인다.
		const auto CountNamed = [&VM](const TCHAR* Name)
		{
			return VM->Members.FilterByPredicate([Name](const FPDRaidHUDMember& M) { return M.Name.ToString() == Name; }).Num();
		};
		auto* OldState = World->SpawnActor<APDPlayerState>();
		OldState->SetPlayerName(TEXT("Traveller"));
		OldState->SetPlayerId(4321);
		State->PlayerArray.AddUnique(OldState);
		VM->Refresh();
		State->PlayerArray.Remove(OldState);
		VM->Refresh();
		auto* NewState = World->SpawnActor<APDPlayerState>();
		NewState->SetPlayerName(TEXT("Traveller"));
		NewState->SetPlayerId(4321);
		State->PlayerArray.AddUnique(NewState);
		VM->Refresh();
		TestEqual(TEXT("Replaced player state of the same player is shown once"), CountNamed(TEXT("Traveller")), 1);
		const FPDRaidHUDMember* Traveller = VM->Members.FindByPredicate([NewState](const FPDRaidHUDMember& M) { return M.PlayerState == NewState; });
		TestTrue(TEXT("The returned player is not left as disconnected"), Traveller && Traveller->Status != EPDRaidHUDMemberStatus::Disconnected);
		State->PlayerArray.AddUnique(OldState);
		VM->Refresh();
		TestEqual(TEXT("Old and new player states listed together are merged"), CountNamed(TEXT("Traveller")), 1);
		State->PlayerArray.Remove(OldState);
		State->PlayerArray.Remove(NewState);

		// 맵 이동 직후 자신의 새 PlayerState가 PC->PlayerState보다 먼저 복제돼도 자신이 동료 칸이나 연결 끊김으로 남지 않는다.
		auto* LateSelf = World->SpawnActor<APDPlayerState>();
		LateSelf->SetPlayerName(TEXT("LateSelf"));
		LateSelf->SetPlayerId(5555);
		LateSelf->SetOwner(PC);
		State->PlayerArray.AddUnique(LateSelf);
		PC->PlayerState = nullptr;
		VM->Refresh();
		TestEqual(TEXT("Own player state is never listed as a teammate"), CountNamed(TEXT("LateSelf")), 0);
		PC->PlayerState = LateSelf;
		VM->Refresh();
		TestEqual(TEXT("Own player state does not leave a disconnected slot"), CountNamed(TEXT("LateSelf")), 0);
		PC->PlayerState = PS;
		State->PlayerArray.Remove(LateSelf);
		VM->Refresh();
		TestEqual(TEXT("Swapping back to the original state leaves no ghost slot"), CountNamed(TEXT("LateSelf")), 0);
	}
	// 회복품(동료에게도 쓸 수 있는 아이템)을 들면 조준점 아래에 자신·동료 사용 키를 안내하고, 무기를 들면 숨긴다.
	const FGameplayTag HealId = FGameplayTag::RequestGameplayTag(TEXT("Item.Id.Consumable.Heal"));
	if (Inventory && Inventory->GetQuickslotItemId(0) == HealId && TestTrue(TEXT("Server holds the recovery quickslot"), Inventory->ServerSelectQuickslot(0)))
	{
		VM->Refresh();
		TestTrue(TEXT("Held recovery item shows self and teammate use hints"), VM->bShowUseHints);
		TestTrue(TEXT("Use hints fall back to the default mouse keys"), VM->SelfUseKey == EKeys::LeftMouseButton && VM->TeammateUseKey == EKeys::RightMouseButton);
		SavePNG(TEXT("HUD_UseHints.png"));
		TestTrue(TEXT("Server holds the weapon again"), Inventory->ServerSelectEquipmentSlot(1));
		VM->Refresh();
		TestFalse(TEXT("Weapon hides recovery use hints"), VM->bShowUseHints);
	}
	else AddError(TEXT("Recovery item was not registered on quickslot 0."));
	if (UPDAbilitySystemComponent* AbilitySystem = PS->GetPDAbilitySystemComponent())
	{
		FActiveGameplayEffectHandle Timed = AbilitySystem->BeginTimedActionState(4.f);
		VM->Refresh();
		TestTrue(TEXT("Timed action reaches the HUD gauge"), VM->bTimedAction && VM->TimedActionDuration > 0.f);
		TestFalse(TEXT("Timed action gauge has a label"), VM->TimedActionLabel.IsEmpty());
		const float PreviousRemaining = VM->TimedActionRemaining;
		World->Tick(LEVELTICK_All, 1.f / 60.f);
		Screen->RefreshRemaining = .09f;
		Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), 1.f / 60.f);
		TestTrue(TEXT("Gauge advances between 0.1 second inventory refreshes"), VM->TimedActionRemaining < PreviousRemaining && VM->bTimedAction);
		SavePNG(TEXT("HUD_Gauge.png"));
		AbilitySystem->EndTimedActionState(Timed);
		Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720), FSlateLayoutTransform()), 1.f / 60.f);
		TestFalse(TEXT("Ended timed action hides the gauge"), VM->bTimedAction);
		UPDGameUserSettings* UserSettings = UPDGameUserSettings::Get();
		const bool bPreviousDamageNumbers = UserSettings && UserSettings->IsDamageNumbersEnabled();
		if (UserSettings) UserSettings->SetDamageNumbersEnabled(false);
		VM->NotifyConfirmedHit(EPDHitMarkerKind::Penetrated, 12.5f, FVector::ZeroVector);
		TestTrue(TEXT("Damage numbers stay hidden when the option is off"), VM->DamageNumbers.IsEmpty());
		SavePNG(TEXT("HUD_Hit.png"));
		VM->NotifyConfirmedHit(EPDHitMarkerKind::Head, 30.f, FVector::ZeroVector);
		SavePNG(TEXT("HUD_Headshot.png"));
		VM->NotifyConfirmedHit(EPDHitMarkerKind::Blocked, 4.f, FVector::ZeroVector);
		SavePNG(TEXT("HUD_Blocked.png"));
		Screen->KillFeedbackRemaining = Screen->KillFeedbackDuration;
		Screen->RefreshCombat(*VM, KillGeometry, 1.f, false);
		SavePNG(TEXT("HUD_Kill.png"));
		VM->NotifyConfirmedHit(EPDHitMarkerKind::Head, 1.f, FVector::ZeroVector);
		Screen->KillFeedbackRemaining = Screen->KillFeedbackDuration * .5f;
		Screen->RefreshCombat(*VM, KillGeometry, 1.f, false);
		SavePNG(TEXT("HUD_HeadKill.png"));
		Screen->KillFeedbackRemaining = 0.f;
		VM->NotifyConfirmedHit(EPDHitMarkerKind::Blocked, 4.f, FVector::ZeroVector);
		TestEqual(TEXT("HUD uses its authored blocked duration"), VM->HitFeedbackRemaining, Screen->GetHitMarkerSeconds(EPDHitMarkerKind::Blocked));
		TestFalse(TEXT("A hit without a kill does not report a kill"), VM->bLastConfirmedHitKilled);
		VM->NotifyConfirmedHit(EPDHitMarkerKind::Blocked, 4.f, FVector::ZeroVector, true);
		TestTrue(TEXT("The killing hit reports the kill"), VM->bLastConfirmedHitKilled);
		const float AuthoredSeconds = Screen->HitMarkerDurations.FindRef(EPDHitMarkerKind::Penetrated);
		Screen->HitMarkerDurations.Add(EPDHitMarkerKind::Penetrated, .47f);
		VM->NotifyConfirmedHit(EPDHitMarkerKind::Penetrated, 1.f, FVector::ZeroVector);
		TestEqual(TEXT("Editing the view's duration changes feedback without changing the ViewModel"), VM->HitFeedbackRemaining, .47f);
		Screen->HitMarkerDurations.Add(EPDHitMarkerKind::Penetrated, AuthoredSeconds);
		if (UserSettings)
		{
			UserSettings->SetDamageNumbersEnabled(true);
			const float OriginalNumberDuration=Screen->DamageNumberDuration;
			Screen->DamageNumberDuration=1.4f;
			Screen->NativeTick(FGeometry::MakeRoot(FVector2D(1280,720),FSlateLayoutTransform()),0.f);
			VM->NotifyConfirmedHit(EPDHitMarkerKind::Head, 30.f, FVector::ZeroVector);
			TestTrue(TEXT("Enabled option queues my confirmed damage"), VM->DamageNumbers.Num() == 1 && VM->DamageNumbers[0].Damage == 30.f
				&& VM->DamageNumbers[0].Kind == EPDHitMarkerKind::Head);
			TestTrue(TEXT("The HUD's edited presentation lifetime reaches new confirmed numbers"),VM->DamageNumbers.Num()==1 && FMath::IsNearlyEqual(VM->DamageNumbers[0].Duration,1.4f));
			Screen->DamageNumberDuration=OriginalNumberDuration;
			UserSettings->SetDamageNumbersEnabled(bPreviousDamageNumbers);
		}
		VM->AdvanceUI(1.5f);
		TestEqual(TEXT("Hit confirmation fades and clears"), VM->HitFeedbackRemaining, 0.f);
		TestTrue(TEXT("Damage numbers expire"), VM->DamageNumbers.IsEmpty());
		auto* Healer=World->SpawnActor<AActor>();
		const auto HealingId=AbilitySystem->BeginReceivedTimedAction(Healer,3.f,true);
		VM->RefreshTimedAction();
		TestTrue(TEXT("Receiving treatment exposes a HUD gauge"),VM->bTimedAction && !VM->bTimedActionIsBeingRevived);
		TestEqual(TEXT("Receiving treatment uses the server duration"),VM->TimedActionDuration,3.f);
		TestEqual(TEXT("Treatment recipient has an explicit label"),VM->TimedActionLabel.ToString(),FString(TEXT("치료받는 중")));
		SavePNG(TEXT("HUD_BeingHealed.png"));
		auto* OtherHealer=World->SpawnActor<AActor>();
		const auto OtherHealingId=AbilitySystem->BeginReceivedTimedAction(OtherHealer,5.f,true);
		const float BeforeHealingTick=VM->TimedActionRemaining;
		World->Tick(LEVELTICK_All,.25f);VM->RefreshTimedAction();
		TestTrue(TEXT("Recipient treatment progress advances with server time"),VM->TimedActionRemaining<BeforeHealingTick);
		AbilitySystem->EndReceivedTimedAction(HealingId);VM->RefreshTimedAction();
		TestTrue(TEXT("One healer ending does not clear another healer's progress"),VM->bTimedAction && VM->TimedActionDuration==5.f);
		AbilitySystem->EndReceivedTimedAction(OtherHealingId);VM->RefreshTimedAction();
		TestFalse(TEXT("Treatment cancellation removes the HUD gauge"),VM->bTimedAction);
		auto OwnTimedState=AbilitySystem->BeginTimedActionState(4.f);
		const auto OverlappingTreatment=AbilitySystem->BeginReceivedTimedAction(Healer,2.f,true);
		VM->RefreshTimedAction();
		TestTrue(TEXT("Receiving treatment remains visible during my own timed action"),VM->TimedActionLabel.ToString()==TEXT("치료받는 중") && VM->TimedActionDuration==2.f);
		AbilitySystem->EndReceivedTimedAction(OverlappingTreatment);VM->RefreshTimedAction();
		TestTrue(TEXT("My own action resumes its display when treatment ends"),VM->bTimedAction && VM->TimedActionDuration==4.f);
		AbilitySystem->EndTimedActionState(OwnTimedState);VM->RefreshTimedAction();

		UPDHealthComponent* Health = Body->FindComponentByClass<UPDHealthComponent>();
		if (TestNotNull(TEXT("Test pawn has a health component"), Health))
		{
			FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(), TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Health, true);
			const FGameplayEffectSpecHandle Damage = AbilitySystem->MakeOutgoingSpec(UPDGE_Damage::StaticClass(), 1.f, AbilitySystem->MakeEffectContext());
			Damage.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, 1000.f);
			AbilitySystem->ApplyGameplayEffectSpecToSelf(*Damage.Data.Get());
			VM->Refresh();
			TestTrue(TEXT("Downed state reaches the HUD"), VM->bDowned);
			TestTrue(TEXT("Downed health is shown instead of zero health"), VM->DownedHealth > 0.f && VM->MaxDownedHealth >= VM->DownedHealth);
			if (Health->GetDownedHealthDrainPerSecond() > 0.f)
				TestEqual(TEXT("Seconds until death come from downed health and drain"), VM->DownedSeconds, VM->DownedHealth / Health->GetDownedHealthDrainPerSecond(), .05f);
			SavePNG(TEXT("HUD_Downed.png"));

			// 소생받는 쪽은 체력 컴포넌트의 복제된 소생 시작 시각(서버 시간)으로 진행 게이지를 본다.
			// 소생 시작은 소생 Ability만 할 수 있어 복제되는 상태 값을 직접 넣는다.
			FStructProperty* LifeProperty = FindFProperty<FStructProperty>(UPDHealthComponent::StaticClass(), TEXT("LifeState"));
			FObjectPropertyBase* ReviverProperty = LifeProperty ? FindFProperty<FObjectPropertyBase>(LifeProperty->Struct, TEXT("Reviver")) : nullptr;
			FFloatProperty* StartProperty = LifeProperty ? FindFProperty<FFloatProperty>(LifeProperty->Struct, TEXT("ReviveStartServerTime")) : nullptr;
			if (TestNotNull(TEXT("Revive source field exists"), ReviverProperty) && TestNotNull(TEXT("Revive start time field exists"), StartProperty))
			{
				void* LifeState = LifeProperty->ContainerPtrToValuePtr<void>(Health);
				ReviverProperty->SetObjectPropertyValue_InContainer(LifeState, Body);
				StartProperty->SetPropertyValue_InContainer(LifeState, static_cast<float>(State->GetServerWorldTimeSeconds()));
				VM->RefreshTimedAction();
				TestTrue(TEXT("Being revived shows the gauge while downed"), VM->bTimedAction && VM->bTimedActionIsBeingRevived);
				TestEqual(TEXT("Revive gauge uses the reviver's revive duration"), VM->TimedActionDuration, Health->GetReviveDuration());
				TestEqual(TEXT("Being revived gauge label"), VM->TimedActionLabel.ToString(), UPDRaidHUDViewModel::Text(TEXT("Gauge.BeingRevived")).ToString());
				const float RemainingBefore = VM->TimedActionRemaining;
				World->Tick(LEVELTICK_All, .5f);
				VM->RefreshTimedAction();
				TestTrue(TEXT("Being revived gauge advances with server time"), VM->TimedActionRemaining < RemainingBefore);
				SavePNG(TEXT("HUD_BeingRevived.png"));
				ReviverProperty->SetObjectPropertyValue_InContainer(LifeState, nullptr);
				VM->RefreshTimedAction();
				TestFalse(TEXT("Interrupted revive hides the gauge"), VM->bTimedAction);
			}
		}
	}
	Screen->RemoveFromRoot();
	VM->DeinitializeViewModel();
	VM->RemoveFromRoot();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Instance->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDConfirmedHitTest, "PADO.UI.Combat.ConfirmedHit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDConfirmedHitTest::RunTest(const FString&)
{
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* PC = World->SpawnActor<APlayerController>();
	auto* PS = World->SpawnActor<APDPlayerState>();
	PS->SetOwner(PC);
	PC->PlayerState = PS;
	UPDAbilitySystemComponent* SourceASC = PS->GetPDAbilitySystemComponent();
	SourceASC->InitAbilityActorInfo(PS, PS);
	auto* Enemy = World->SpawnActor<APDRangedEnemy>();
	Enemy->DispatchBeginPlay();
	UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Enemy);
	if (!TestNotNull(TEXT("Enemy exposes its actual ASC"), TargetASC)) return false;
	TargetASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetMaxHealthAttribute(), 100.f);
	TargetASC->SetNumericAttributeBase(UPDHealthAttributeSet::GetHealthAttribute(), 100.f);
	auto* Feedback = World->GetSubsystem<UPDHitFeedbackSubsystem>();
	Feedback->BindEnemy(Enemy);
	Feedback->BindEnemy(Enemy);
	TestEqual(TEXT("Enemy damage is subscribed once"), Feedback->DamageBindings.Num(), 1);
	auto Context = SourceASC->MakeEffectContext();
	Context.AddInstigator(PS, PS);
	auto* Source = NewObject<UPDAbilitySourceComponent>(PS);
	auto* Definition = NewObject<UPDFireActionDefinition>(Source);
	Source->ConfigureAbilityDefinition(Definition);
	Context.AddSourceObject(Source);
	auto Damage = SourceASC->MakeOutgoingSpec(UPDGE_Damage::StaticClass(), 1.f, Context);
	Damage.Data->SetSetByCallerMagnitude(TAG_PD_Data_Damage, 10.f);
	TestFalse(TEXT("Missing hit bone never invents a headshot"), Feedback->IsConfirmedHeadshot(*Damage.Data.Get()));
	TargetASC->ApplyGameplayEffectSpecToSelf(*Damage.Data.Get());
	TestEqual(TEXT("Confirmed enemy damage routes only to its attacker"), Feedback->Relays.Num(), 1);
	auto* Relay = Feedback->GetRelay(PC);
	TestTrue(TEXT("Feedback channel is owner-only"), Relay && Relay->bOnlyRelevantToOwner && Relay->GetOwner() == PC);
	FHitResult Hit;
	Hit.BoneName = TEXT("head");
	Damage.Data->GetContext().AddHitResult(Hit, true);
	TestFalse(TEXT("A head bone alone is not a headshot; the server damage result decides"), Feedback->IsConfirmedHeadshot(*Damage.Data.Get()));
	auto HeadDamage = SourceASC->MakeOutgoingSpec(UPDGE_Damage::StaticClass(), 1.f, Context);
	HeadDamage.Data->AddDynamicAssetTag(TAG_PD_Damage_Part_Head);
	TestTrue(TEXT("Server head result is a headshot"), Feedback->IsConfirmedHeadshot(*HeadDamage.Data.Get()));
	FPDDamageEvent HeadEvent(*HeadDamage.Data.Get());
	TestTrue(TEXT("Head hit uses the thick X"), UPDHitFeedbackSubsystem::ClassifyHit(HeadEvent) == EPDHitMarkerKind::Head);
	FPDDamageEvent BodyEvent(*Damage.Data.Get());
	TestTrue(TEXT("A body hit, or any hit on a target without a head, is the plain X"), UPDHitFeedbackSubsystem::ClassifyHit(BodyEvent) == EPDHitMarkerKind::Penetrated);
	FPDDamageEvent BlockedHeadEvent(*HeadDamage.Data.Get());
	BlockedHeadEvent.ArmorReductionSteps = 1;
	TestTrue(TEXT("A head hit stopped by the helmet is a blocked diamond"), UPDHitFeedbackSubsystem::ClassifyHit(BlockedHeadEvent) == EPDHitMarkerKind::Blocked);
	FPDDamageEvent BlockedBodyEvent(*Damage.Data.Get());
	BlockedBodyEvent.ArmorReductionSteps = 2;
	TestTrue(TEXT("A body hit stopped by the vest is a blocked diamond"), UPDHitFeedbackSubsystem::ClassifyHit(BlockedBodyEvent) == EPDHitMarkerKind::Blocked);
	TestTrue(TEXT("No hit point falls back to the target"), UPDHitFeedbackSubsystem::GetHitLocation(*Damage.Data.Get(), Enemy).Equals(Enemy->GetActorLocation()));
	Hit.bBlockingHit = true;
	Hit.ImpactPoint = FVector(10.f, 20.f, 30.f);
	Damage.Data->GetContext().AddHitResult(Hit, true);
	TestTrue(TEXT("Damage number sits at the confirmed impact"), UPDHitFeedbackSubsystem::GetHitLocation(*Damage.Data.Get(), Enemy).Equals(FVector(10.f, 20.f, 30.f)));
	Hit.BoneName = TEXT("spine_01");
	Damage.Data->GetContext().AddHitResult(Hit, true);
	TestFalse(TEXT("Body hit stays a body hit"), Feedback->IsConfirmedHeadshot(*Damage.Data.Get()));
	Feedback->Deinitialize();
	TestEqual(TEXT("World cleanup releases damage listeners"), Feedback->DamageBindings.Num(), 0);
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Instance->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaidLoadingTest, "PADO.UI.RaidHUD.LoadingStartSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDRaidLoadingTest::RunTest(const FString&)
{
	const auto KeyOf = [](const FText& Text)
	{
		FName TableId;
		FString Key;
		FTextInspector::GetTableIdAndKey(Text, TableId, Key);
		return Key;
	};
	ICommonInputModule::GetSettings().LoadData();
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->AddToRoot();
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	auto* State = World->SpawnActor<APDRaidGameState>();
	World->SetGameState(State);
	auto* Screen = CreateWidget<UPDRaidLoadingWidget>(Instance, UPDRaidLoadingWidget::StaticClass());
	Screen->AddToRoot();
	Screen->TakeWidget();
	Screen->RaidState = State;
	Screen->RefreshStatus();
	TestEqual(TEXT("Waiting for other players before the start save"), KeyOf(Screen->StatusText->GetText()), FString(TEXT("Raid.Loading.Waiting")));
	// 전원 로딩 뒤 출격 기록 저장 대기는 복제 값으로 안내한다.
	FindFProperty<FBoolProperty>(APDRaidGameState::StaticClass(), TEXT("bRaidStartPending"))->SetPropertyValue_InContainer(State, true);
	Screen->RefreshStatus();
	TestEqual(TEXT("Start save pending is announced"), KeyOf(Screen->StatusText->GetText()), FString(TEXT("Raid.Loading.Saving")));
	// 다른 요청 결과는 무시하고, 본인 출격 기록 저장 실패만 보류 안내로 바꾼다.
	Screen->HandleRequestResult(TEXT("LeaveRaid"), false, TEXT("other"));
	TestFalse(TEXT("Unrelated results are ignored"), Screen->bStartSaveFailed);
	Screen->HandleRequestResult(TEXT("RaidStartSave"), false, TEXT("출격 기록 저장에 실패하여 시작을 보류합니다."));
	TestTrue(TEXT("Start save failure is held"), Screen->bStartSaveFailed);
	TestEqual(TEXT("Start save failure is announced"), KeyOf(Screen->StatusText->GetText()), FString(TEXT("Raid.Loading.SaveFailed")));
	Screen->RemoveFromRoot();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	Instance->RemoveFromRoot();
	return true;
}

#endif
