#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "Components/BoxComponent.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "GameFramework/Character.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyCoverLifecycleTest, "PADO.AI.RangedEnemy.CoverLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRangedEnemyCoverLifecycleTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Cover lifecycle world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* EnemyA = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemy* EnemyB = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemyController* A = World->SpawnActor<APDRangedEnemyController>(Spawn);
	APDRangedEnemyController* B = World->SpawnActor<APDRangedEnemyController>(Spawn);
	ACharacter* Threat = World->SpawnActor<ACharacter>(Spawn);
	AActor* Wall = World->SpawnActor<AActor>(Spawn);
	if (!EnemyA || !EnemyB || !A || !B || !Threat || !Wall)
	{
		AddError(TEXT("Cover lifecycle actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	A->SetPawn(EnemyA);
	B->SetPawn(EnemyB); // No StateTree assets or navmesh are needed for reservation/lifecycle checks.
	EnemyA->SetActorLocation(FVector(0, 0, 100));
	EnemyB->SetActorLocation(FVector(0, 700, 100));
	Threat->SetActorLocation(FVector(400, 0, 100));
	UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(10, 80, 180));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	Wall->SetActorLocation(FVector(200, 0, 180));
	FPDAICoverSelection Cover;
	Cover.HideLocation = FVector::ZeroVector;
	Cover.FireLocation = FVector(0, 250, 0);
	TestTrue(TEXT("First enemy reserves hide and fire positions"), A->TryReserveCover(Cover, false));
	TestFalse(TEXT("Same position is unavailable to another enemy"), B->TryReserveCover(Cover, false));
	FPDAICoverSelection Nearby = Cover;
	Nearby.HideLocation.X += 20;
	Nearby.FireLocation.X += 20;
	TestFalse(TEXT("Slightly different EQS coordinates still conflict"), B->TryReserveCover(Nearby, true));
	FPDAICoverSelection FireOverlap;
	FireOverlap.HideLocation = FVector(1000, 0, 0);
	FireOverlap.FireLocation = FVector(0, 270, 0);
	TestFalse(TEXT("A separate hide point cannot share a reserved fire position"), B->TryReserveCover(FireOverlap, false));
	FPDAICoverSelection OtherFloor = Cover;
	OtherFloor.HideLocation.Z += 500;
	OtherFloor.FireLocation.Z += 500;
	TestTrue(TEXT("A distant floor does not share the reservation"), B->IsCoverAvailable(OtherFloor));

	A->CurrentTarget = Threat;
	A->TargetSensing->RememberVisibleTarget(*Threat);
	A->SelectedCover = Cover;
	A->CoverSearchStatus = EPDAICoverSearchStatus::Ready;
	const uint32 OldRevision = A->BeginCoverCycle();
	TestTrue(TEXT("Reserved pair starts a cover cycle"), A->IsCoverCycleCurrent(OldRevision));
	A->RefreshSelectedCover();
	TestTrue(TEXT("An effective wall retains the same cover"), A->IsCoverCycleCurrent(OldRevision));
	Threat->SetActorLocation(FVector(400, 500, 100));
	A->RefreshSelectedCover();
	TestTrue(TEXT("An unseen target movement is not tracked through the wall"), A->IsCoverCycleCurrent(OldRevision));
	A->TargetSensing->RememberVisibleTarget(*Threat); // Simulate a new visual observation.
	EnemyA->SetCoverHold(true);
	A->RefreshSelectedCover();
	// An exposure caused by a new observed threat position is held for the short grace (default 0.3s) before invalidation.
	TestTrue(TEXT("A brief newly observed exposure keeps the cover during the grace"), A->IsCoverCycleCurrent(OldRevision));
	TestTrue(TEXT("The grace keeps the reservation"), A->CombatReservation.IsSet());
	for (int32 Step = 0; Step < 7; ++Step) World->Tick(LEVELTICK_TimeOnly, 0.05f);
	A->RefreshSelectedCover();
	TestFalse(TEXT("Newly observed exposure invalidates the old StateTree coordinates"), A->IsCoverCycleCurrent(OldRevision));
	TestFalse(TEXT("Exposed cover releases its reservation immediately"), A->CombatReservation.IsSet());
	TestTrue(TEXT("Exposure requests another search"), A->bCoverRefreshRequested);
	TestTrue(TEXT("Firing stays on hold until the old cycle exits"), EnemyA->IsCoverHoldActive());
	A->StartCoverSearch(Threat);
	TestTrue(TEXT("Old cycle must exit before another selection is published"), A->bCoverRefreshRequested && A->ActiveCoverCycle.IsSet());
	TestEqual(TEXT("Search is deferred while old movement tasks remain active"), A->GetCoverSearchStatus(), EPDAICoverSearchStatus::Failed);
	A->FinishCoverCycle(OldRevision);
	TestFalse(TEXT("Finishing the old cycle allows a new search"), A->ActiveCoverCycle.IsSet());
	TestTrue(TEXT("Finishing the old cycle preserves the pending refresh"), A->bCoverRefreshRequested);
	A->EndCombatFocus();
	TestTrue(TEXT("A parent combat exit does not discard an exposure-triggered refresh"), A->bCoverRefreshRequested);
	EnemyA->SetCoverHold(false);
	EnemyA->SetCoverFallbackActive(false);
	A->SelectedCover = Cover;
	A->CoverSearchStatus = EPDAICoverSearchStatus::Ready;
	TestTrue(TEXT("Released cover can be reserved again"), A->TryReserveCover(Cover, false));
	const uint32 NewRevision = A->BeginCoverCycle();
	A->FinishCoverCycle(OldRevision);
	TestTrue(TEXT("A late old exit cannot release the new cycle"), A->IsCoverCycleCurrent(NewRevision));
	A->FinishCoverCycle(NewRevision);
	TestTrue(TEXT("Movement failure or cycle exit makes the space available"), B->IsCoverAvailable(Cover));
	TSharedPtr<FEnvQueryResult> LateResult = MakeShared<FEnvQueryResult>();
	LateResult->QueryID = 77;
	A->OnCoverQueryFinished(LateResult);
	TestFalse(TEXT("A canceled query cannot reserve the previous cover again"), A->CombatReservation.IsSet());

	// Unseen-hit cover is reserved too, and checks only the recorded threat position.
	A->CurrentTarget = nullptr;
	A->bHasHitDirectionToInvestigate = true;
	A->HitThreatEyeLocation = FVector(400, 0, 164);
	A->HitThreatActor = Threat;
	A->SelectedHitCover = Cover;
	A->HitCoverSearchStatus = EPDAICoverSearchStatus::Ready;
	TestTrue(TEXT("Unseen-hit response reserves cover"), A->TryReserveCover(Cover, true));
	A->RefreshSelectedCover();
	TestTrue(TEXT("Unseen-hit cover keeps the original threat snapshot"), A->HasSelectedHitCover());
	TestFalse(TEXT("Combat cover cannot overlap another enemy's unseen-hit cover"), B->TryReserveCover(Cover, false));
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	A->RefreshSelectedCover();
	TestTrue(TEXT("Removed cover falls back to investigating the recorded hit direction"), A->HasHitCoverSearchFailed());
	TestTrue(TEXT("Invalid cover does not discard the investigation direction"), A->HasHitDirectionToInvestigate());
	TestFalse(TEXT("Failed unseen-hit cover releases its reservation"), A->HitReservation.IsSet());

	TestTrue(TEXT("Another enemy can acquire the released cover"), B->TryReserveCover(Cover, false));
	B->EndCombatFocus();
	TestFalse(TEXT("Combat end releases the reserved cover"), B->CombatReservation.IsSet());
	TestTrue(TEXT("Reserve again before unpossessing"), B->TryReserveCover(Cover, true));
	B->OnUnPossess();
	TestFalse(TEXT("Unpossess releases unseen-hit cover"), B->HitReservation.IsSet());
	TestTrue(TEXT("Reserve before death cleanup"), A->TryReserveCover(Cover, false));
	A->OnControlledEnemyDied(nullptr);
	TestFalse(TEXT("Death cleanup releases combat cover"), A->CombatReservation.IsSet());
	TestFalse(TEXT("Death cleanup releases unseen-hit cover"), A->HitReservation.IsSet());
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
