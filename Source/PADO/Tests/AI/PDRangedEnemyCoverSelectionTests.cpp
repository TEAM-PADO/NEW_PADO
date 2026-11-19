#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Tests/PDTestWorldUtils.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AI/RangedEnemy/PDRangedEnemyController.h"
#include "AI/RangedEnemy/PDAIStateTreeTasks.h"
#include "Components/BoxComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRangedEnemyCoverSelectionTest, "PADO.AI.RangedEnemy.CoverRouteSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRangedEnemyCoverSelectionTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Cover route world"), World)) return false;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APDRangedEnemy* Enemy = World->SpawnActor<APDRangedEnemy>(Spawn);
	APDRangedEnemyController* AI = World->SpawnActor<APDRangedEnemyController>(Spawn);
	if (!Enemy || !AI)
	{
		AddError(TEXT("Cover route actors could not be spawned"));
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	AI->SetPawn(Enemy);
	FName Failure;
	FPDAICoverRouteEvaluation Route;
	const FVector FarThreat(-1000, 0, 100);
	const TArray<FVector> ShortRoute = {FVector::ZeroVector, FVector(0, 500, 0)};
	TestTrue(TEXT("An exposed entry route is allowed, with a cost"),
		AI->GetCoverComponent()->EvaluateCoverRoute(ShortRoute, FarThreat, nullptr, 2000.0f, false, Route, Failure));
	TestEqual(TEXT("Route length is measured along the path"), Route.Length, 500.0f);
	TestTrue(TEXT("Open route exposure covers its entire sampled length"), FMath::IsNearlyEqual(Route.ExposedLength, Route.Length, 0.01f));
	const float OpenScore = Route.Score;
	TestTrue(TEXT("Exposure increases cost"), OpenScore > Route.Length);

	const TArray<FVector> WallDetour = {FVector::ZeroVector, FVector(0, 900, 0), FVector(100, 900, 0), FVector(100, 0, 0)};
	TestTrue(TEXT("An initial detour may be allowed within the entry limit"),
		AI->GetCoverComponent()->EvaluateCoverRoute(WallDetour, FarThreat, nullptr, 2000.0f, false, Route, Failure));
	TestEqual(TEXT("A destination only 100cm away actually requires 1900cm travel"), Route.Length, 1900.0f);
	TestTrue(TEXT("A farther direct destination outranks the large detour"), OpenScore < Route.Score);
	TestFalse(TEXT("Entry travel exceeding the radius budget is rejected"),
		AI->GetCoverComponent()->EvaluateCoverRoute(WallDetour, FarThreat, nullptr, 800.0f, false, Route, Failure));
	TestTrue(TEXT("Long entry reports the correct reason"), Failure == FName(TEXT("EntryRouteTooLong")));
	TestFalse(TEXT("A building-sized detour cannot be a peek route"),
		AI->GetCoverComponent()->EvaluateCoverRoute(WallDetour, FarThreat, nullptr, AI->MaxPeekPathLengthCm, true, Route, Failure));

	const TArray<FVector> ShortCorner = {FVector::ZeroVector, FVector(100, 50, 0), FVector(200, 0, 0)};
	TestTrue(TEXT("A small corner movement is a valid peek"),
		AI->GetCoverComponent()->EvaluateCoverRoute(ShortCorner, FarThreat, nullptr, AI->MaxPeekPathLengthCm, true, Route, Failure));
	const TArray<FVector> AroundWall = {FVector::ZeroVector, FVector(0, 100, 0), FVector(200, 100, 0), FVector(200, 0, 0)};
	TestFalse(TEXT("Even a short absolute path is rejected when its detour ratio is excessive"),
		AI->GetCoverComponent()->EvaluateCoverRoute(AroundWall, FarThreat, nullptr, AI->MaxPeekPathLengthCm, true, Route, Failure));
	TestTrue(TEXT("Excessive peek detour reports the correct reason"), Failure == FName(TEXT("PeekRouteDetour")));
	TestTrue(TEXT("Standing up in the same crouch-cover location needs no travel"),
		AI->GetCoverComponent()->EvaluateCoverRoute({FVector::ZeroVector, FVector::ZeroVector}, FarThreat, nullptr, 400.0f, true, Route, Failure));
	TestEqual(TEXT("No-travel peek has zero cost"), Route.Score, 0.0f);

	AI->CoverRouteSampleSpacingCm = 1000.0f;
	TestFalse(TEXT("Continuous segment distance catches passing through the threat between samples"),
		AI->GetCoverComponent()->EvaluateCoverRoute({FVector(-500, 0, 0), FVector(500, 0, 0)}, FVector::ZeroVector,
			nullptr, 2000.0f, false, Route, Failure));
	TestTrue(TEXT("Threat crossing reports the correct reason"), Failure == FName(TEXT("RouteApproachesThreat")));
	TestTrue(TEXT("An enemy already near the threat may move away"),
		AI->GetCoverComponent()->EvaluateCoverRoute({FVector(100, 0, 0), FVector(1000, 0, 0)}, FVector::ZeroVector,
			nullptr, 2000.0f, false, Route, Failure));
	TestFalse(TEXT("Being initially close does not allow moving through the threat first"),
		AI->GetCoverComponent()->EvaluateCoverRoute({FVector(100, 0, 0), FVector::ZeroVector, FVector(1000, 0, 0)}, FVector::ZeroVector,
			nullptr, 2000.0f, false, Route, Failure));
	AI->CoverRouteSampleSpacingCm = 100.0f;
	TestTrue(TEXT("A nearby route that moves away can be evaluated"),
		AI->GetCoverComponent()->EvaluateCoverRoute(ShortRoute, FVector(-200, 0, 0), nullptr, 2000.0f, false, Route, Failure));
	TestTrue(TEXT("Travel near the threat adds a proximity penalty"), Route.Score > OpenScore);
	TestTrue(TEXT("Duplicate nav points do not break route sampling"),
		AI->GetCoverComponent()->EvaluateCoverRoute({FVector::ZeroVector, FVector::ZeroVector, FVector(0, 500, 0)},
			FarThreat, nullptr, 2000.0f, false, Route, Failure));
	TestTrue(TEXT("Duplicate points keep the same cost"), FMath::IsNearlyEqual(Route.Score, OpenScore, 0.01f));
	TestFalse(TEXT("An empty navigation route is rejected"), AI->GetCoverComponent()->EvaluateCoverRoute({}, FarThreat, nullptr, 2000.0f, false, Route, Failure));

	AActor* Wall = World->SpawnActor<AActor>(Spawn);
	if (TestNotNull(TEXT("Exposure test wall"), Wall))
	{
		UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
		Wall->SetRootComponent(Box);
		Box->SetBoxExtent(FVector(10, 2000, 500));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->RegisterComponent();
		Wall->SetActorLocation(FVector(-500, 0, 250));
		TestTrue(TEXT("A route behind a real wall can be evaluated"),
			AI->GetCoverComponent()->EvaluateCoverRoute({FVector::ZeroVector, FVector(0, 600, 0)}, FarThreat, nullptr, 2000.0f, false, Route, Failure));
		TestEqual(TEXT("The wall removes sampled exposure"), Route.ExposedLength, 0.0f);
		TestTrue(TEXT("A longer protected route outranks a shorter fully exposed route"), Route.Score < OpenScore);
	}
	TestEqual(TEXT("Native cover movement default is 500cm/s"), AI->GetCoverMoveSpeed(), 500.0f);
	TestEqual(TEXT("New StateTree speed data defaults to 500cm/s"), FPDAICoverRunSpeedData().RunSpeed, 500.0f);
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
