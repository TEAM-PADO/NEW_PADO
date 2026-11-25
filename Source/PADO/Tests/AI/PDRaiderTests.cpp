#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "AI/Raider/PDEnvQueryTest_RaiderZone.h"
#include "AI/Raider/PDRaiderStatsComponent.h"
#include "AI/Raider/PDRaiderStatsData.h"
#include "AI/Raider/PDRaiderTerritoryController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "AI/Raider/PDRaiderZone.h"
#include "AI/Noise/PDNoiseMessage.h"
#include "AI/RangedEnemy/PDRangedEnemy.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryOption.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "TPSCharacterBase.h"

namespace PDRaiderTests
{
	struct FWorldScope
	{
		FWorldContext* Context = nullptr;
		UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
		~FWorldScope() { PDTestWorldUtils::DestroyTestWorld(World); }
	};

	/** 위치만 있는 시험용 대상(플레이어 자리). */
	AActor* SpawnMarker(UWorld& World, const FVector& Location)
	{
		AActor* Actor = World.SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Root->SetMobility(EComponentMobility::Movable);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorLocation(Location);
		return Actor;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderZoneTest,
	"PADO.AI.Raider.Zone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderZoneTest::RunTest(const FString& Parameters)
{
	using namespace PDRaiderTests;

	// 규칙: 구역 40m + 경고대 15m 안이면 새로 교전, 교전 중이면 구역 + 30m까지 유지.
	TestTrue(TEXT("구역 안(30m)은 교전"), APDRaiderZone::ShouldEngageAt(3000.0f, 4000.0f, 1500.0f));
	TestTrue(TEXT("경고대(50m)는 교전"), APDRaiderZone::ShouldEngageAt(5000.0f, 4000.0f, 1500.0f));
	TestFalse(TEXT("경고대 밖(60m)은 새로 교전하지 않음"), APDRaiderZone::ShouldEngageAt(6000.0f, 4000.0f, 1500.0f));
	TestTrue(TEXT("교전 유지 거리(65m) 안은 유지"), APDRaiderZone::ShouldKeepAt(6500.0f, 4000.0f, 3000.0f));
	TestFalse(TEXT("교전 유지 거리(75m) 밖은 유지하지 않음"), APDRaiderZone::ShouldKeepAt(7500.0f, 4000.0f, 3000.0f));

	FWorldScope Scope;
	if (!TestNotNull(TEXT("시험 월드"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	APDRaiderZone* Zone = World.SpawnActor<APDRaiderZone>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("구역"), Zone)) return false;
	TestEqual(TEXT("기본 구역 반지름 40m"), Zone->GetZoneRadius(), 4000.0f);
	TestTrue(TEXT("구역 판정은 수평 거리(높이 무시)"), Zone->ContainsLocation(FVector(3900.0f, 0.0f, 2000.0f)));
	TestFalse(TEXT("가장자리 1m 안쪽 여유를 주면 39.5m는 밖"), Zone->ContainsLocation(FVector(3950.0f, 0.0f, 0.0f), -100.0f));

	AActor* Inside = SpawnMarker(World, FVector(3000.0f, 0.0f, 0.0f));
	AActor* InBand = SpawnMarker(World, FVector(0.0f, 5000.0f, 0.0f));
	AActor* Outside = SpawnMarker(World, FVector(-6000.0f, 0.0f, 0.0f));
	TestTrue(TEXT("구역 안 대상은 적대 + 교전 기록"), Zone->CheckHostileAt(*Inside, 0.0) && Zone->IsEngaged(*Inside));
	TestTrue(TEXT("경고대 대상은 적대"), Zone->CheckHostileAt(*InBand, 0.0));
	TestFalse(TEXT("구역 밖 대상은 공격하지 않음"), Zone->CheckHostileAt(*Outside, 0.0) || Zone->IsEngaged(*Outside));

	// 먼저 공격한 플레이어는 구역 밖이어도 유지 거리 안이면 공격한다.
	Zone->EngageAt(*Outside, 1.0);
	TestTrue(TEXT("공격한 대상(구역 밖 60m)은 적대"), Zone->CheckHostileAt(*Outside, 1.0));
	Outside->SetActorLocation(FVector(-8000.0f, 0.0f, 0.0f));
	TestFalse(TEXT("유지 거리 밖(80m)이면 공격하지 않음"), Zone->CheckHostileAt(*Outside, 2.0));
	Zone->ExpireEngagements(30.0);
	TestTrue(TEXT("해제 시간(60초) 전에는 교전 기록 유지"), Zone->IsEngaged(*Outside));
	Outside->SetActorLocation(FVector(-6500.0f, 0.0f, 0.0f));
	TestTrue(TEXT("해제 전에 유지 거리 안으로 돌아오면 다시 적대"), Zone->CheckHostileAt(*Outside, 31.0));
	Outside->SetActorLocation(FVector(-8000.0f, 0.0f, 0.0f));
	Zone->ExpireEngagements(92.0);
	TestFalse(TEXT("유지 거리 밖에서 60초가 지나면 교전 해제"), Zone->IsEngaged(*Outside));
	Outside->SetActorLocation(FVector(-6500.0f, 0.0f, 0.0f));
	TestFalse(TEXT("해제 뒤에는 경고대 밖에서 공격하지 않음"), Zone->CheckHostileAt(*Outside, 93.0));

	// 유지 거리 안에 있으면 보이지 않아도 교전을 이어 간다.
	Zone->ExpireEngagements(500.0);
	TestTrue(TEXT("구역 안 대상은 오래 지나도 교전 유지"), Zone->IsEngaged(*Inside));
	TestTrue(TEXT("유지 거리 안 교전 대상이 있으면 교전 진행 중"), Zone->HasActiveEngagement());

	// 교전 진행 중 판정: 교전 대상이 모두 유지 거리 밖이면 진행 중이 아니다(약탈자 정리·복귀를 함).
	APDRaiderZone* Quiet = World.SpawnActor<APDRaiderZone>(FVector(0.0f, 50000.0f, 0.0f), FRotator::ZeroRotator);
	TestFalse(TEXT("교전 대상이 없으면 진행 중 아님"), Quiet->HasActiveEngagement());
	AActor* Far = SpawnMarker(World, FVector(8000.0f, 50000.0f, 0.0f));
	Quiet->EngageAt(*Far, 0.0);
	TestFalse(TEXT("교전 대상이 유지 거리 밖(80m)이면 진행 중 아님"), Quiet->HasActiveEngagement());
	Far->SetActorLocation(FVector(6000.0f, 50000.0f, 0.0f));
	TestTrue(TEXT("유지 거리 안(60m)으로 오면 진행 중"), Quiet->HasActiveEngagement());

	TestFalse(TEXT("플레이어가 아니면 적대하지 않음"), APDRaiderZone::IsHostileForRaider(nullptr, Inside));
	TestNull(TEXT("등록되지 않은 폰은 구역 없음"), APDRaiderZone::FindZoneForPawn(nullptr));

	// 에디터 도구: 엄폐 EQS 선택지마다 구역 필터를 한 번만 붙인다.
	UEnvQuery* Query = NewObject<UEnvQuery>(GetTransientPackage());
	UEnvQueryOption* Option = NewObject<UEnvQueryOption>(Query);
	Query->GetOptionsMutable().Add(Option);
	TestTrue(TEXT("필터 추가"), UPDEnvQueryTest_RaiderZone::AddToQuery(Query));
	TestFalse(TEXT("이미 있으면 다시 붙이지 않음"), UPDEnvQueryTest_RaiderZone::AddToQuery(Query));
	TestEqual(TEXT("선택지의 시험 1개"), Option->Tests.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderTerritoryTest,
	"PADO.AI.Raider.TerritoryResponse", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderTerritoryTest::RunTest(const FString& Parameters)
{
	PDRaiderTests::FWorldScope Scope;
	if (!TestNotNull(TEXT("World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	APDRaiderZone* Zone = World.SpawnActor<APDRaiderZone>();
	const FTransform Spawn(FRotator::ZeroRotator, FVector(680.0, 180.0, 100.0));
	APDRangedEnemy* Raider = World.SpawnActorDeferred<APDRangedEnemy>(APDRangedEnemy::StaticClass(), Spawn,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	APDRaiderTerritoryController* AI = World.SpawnActor<APDRaiderTerritoryController>();
	ATPSCharacterBase* Shooter = PDCharacterTestUtils::SpawnPlayerCharacter(&World, FVector(0.0, 0.0, 100.0));
	APlayerController* Player = World.SpawnActor<APlayerController>();
	if (!Zone || !Raider || !AI || !Shooter || !Shooter->GetPlayerState() || !Player) return false;
	Raider->AutoPossessAI = EAutoPossessAI::Disabled;
	Raider->FinishSpawning(Spawn);
	Raider->DispatchBeginPlay();
	Player->PlayerState = Shooter->GetPlayerState();
	Player->PlayerState->SetOwner(Player);
	Player->Possess(Shooter);
	Player->SetControlRotation(FRotator::ZeroRotator);
	AI->Possess(Raider);
	const auto SpawnSupport = [&World](const FVector& Location)
	{
		const FTransform Transform(FRotator::ZeroRotator, Location);
		APDRangedEnemy* Pawn = World.SpawnActorDeferred<APDRangedEnemy>(APDRangedEnemy::StaticClass(), Transform,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		APDRaiderTerritoryController* Controller = World.SpawnActor<APDRaiderTerritoryController>();
		if (!Pawn || !Controller) return static_cast<APDRaiderTerritoryController*>(nullptr);
		Pawn->AutoPossessAI = EAutoPossessAI::Disabled;
		Pawn->FinishSpawning(Transform);
		Pawn->DispatchBeginPlay();
		Controller->Possess(Pawn);
		return Controller;
	};
	APDRaiderTerritoryController* Support = SpawnSupport(FVector(1150.0, 350.0, 100.0));
	APDRaiderTerritoryController* Distant = SpawnSupport(FVector(2000.0, 400.0, 100.0));
	if (!Support || !Distant) return false;
	Zone->RegisterRaidersInZone();
	TestTrue(TEXT("Player inside the registered territory is hostile"), AI->IsHostile(Shooter));

	const FVector NoiseInside(150.0, 400.0, 100.0);
	const FVector NoiseOutside(4200.0, 0.0, 100.0);
	const UAISense_Hearing* Hearing = GetDefault<UAISense_Hearing>();
	AI->HandleTerritoryPerception(Shooter, FAIStimulus(*Hearing, 1.0f, NoiseOutside, Raider->GetActorLocation()));
	TestFalse(TEXT("Noise outside the radius is ignored"), AI->HasNoiseToInvestigate());
	AI->HandleTerritoryPerception(Shooter, FAIStimulus(*Hearing, 1.0f, NoiseInside, Raider->GetActorLocation()));
	TestTrue(TEXT("Hear an inside location without acquiring the shooter"), AI->HasNoiseToInvestigate()
		&& AI->GetInvestigateLocation() == NoiseInside && !AI->PursuitTarget.IsValid());

	AActor* Wall = World.SpawnActor<AActor>();
	UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(10.0, 80.0, 130.0));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->RegisterComponent();
	Wall->SetActorLocation(FVector(650.0, 0.0, 100.0));

	FPDNoiseMessage Shot;
	Shot.Location = Shooter->GetActorLocation();
	Shot.Instigator = Shooter;
	Shot.NoiseTag = TEXT("Gunshot");
	Zone->HandleGunfire(TAG_PD_Message_AI_Noise, Shot);
	TestEqual(TEXT("Nearby wall impact identifies the shooter"), AI->PursuitTarget.Get(), static_cast<APawn*>(Shooter));
	// An attack from inside the zone alerts every raider in the zone, even far from the impact.
	TestEqual(TEXT("An inside attack alerts the support raider"), Support->PursuitTarget.Get(), static_cast<APawn*>(Shooter));
	TestEqual(TEXT("An inside attack alerts the distant raider"), Distant->PursuitTarget.Get(), static_cast<APawn*>(Shooter));

	Shooter->SetActorLocation(NoiseOutside);
	AI->UpdatePursuit();
	TestFalse(TEXT("Pursuit ends after the shooter leaves the radius"), AI->PursuitTarget.IsValid());
	// Move the boundary across the same shooter-to-wall setup that identified an inside impact above.
	Shooter->SetActorLocation(FVector(0.0, 0.0, 100.0));
	Zone->SetActorLocation(FVector(900.0, 0.0, 0.0));
	const float OriginalRadius = Zone->ZoneRadius;
	Zone->ZoneRadius = 500.0f;
	Shot.Location = Shooter->GetActorLocation();
	Zone->HandleGunfire(TAG_PD_Message_AI_Noise, Shot);
	TestEqual(TEXT("A nearby wall impact from outside identifies the boundary attacker"), AI->BoundaryAttacker.Get(), static_cast<APawn*>(Shooter));
	TestEqual(TEXT("A wall impact alerts the nearby support outside the direct impact radius"), Support->BoundaryAttacker.Get(), static_cast<APawn*>(Shooter));
	TestFalse(TEXT("Support does not relay the alert to more distant raiders"), Distant->BoundaryAttacker.IsValid());
	AI->EndBoundaryGuard(*Raider, false);
	Support->EndBoundaryGuard(*CastChecked<APDRangedEnemy>(Support->GetPawn()), false);
	Zone->SetActorLocation(FVector::ZeroVector);
	Zone->ZoneRadius = OriginalRadius;
	Shooter->SetActorLocation(NoiseOutside);
	UPDGE_Damage::ApplyDamage(*Shooter->GetAbilitySystemComponent(), *Raider->GetAbilitySystemComponent(), 10.0f, Shooter);
	TestFalse(TEXT("An outside attacker does not become a chase destination"), AI->PursuitTarget.IsValid());
	TestEqual(TEXT("An outside hit immediately identifies the boundary attacker"), AI->BoundaryAttacker.Get(), static_cast<APawn*>(Shooter));
	TestEqual(TEXT("An outside hit alerts the nearby support"), Support->BoundaryAttacker.Get(), static_cast<APawn*>(Shooter));
	TestFalse(TEXT("An outside hit leaves distant raiders alone"), Distant->BoundaryAttacker.IsValid());
	TestTrue(TEXT("The marked outside shooter is eligible for return fire"), AI->IsHostile(Shooter));
	const double Now = World.GetTimeSeconds();
	AI->UpdateBoundaryGuard(*Zone, *Raider, Now + 8.1);
	TestTrue(TEXT("The guard countdown lasts ten seconds"), FMath::IsNearlyEqual(AI->BoundaryGuardUntil, Now + 18.1));
	AI->UpdateBoundaryGuard(*Zone, *Raider, Now + 18.2);
	TestTrue(TEXT("An expired guard returns to the recorded home"), AI->ReturnHomeUntil > Now);
	// Decision A (11-24): an attacker stays an enemy outside the zone while within the keep distance.
	TestTrue(TEXT("An attacker stays hostile outside the zone within the keep distance"), AI->IsHostile(Shooter));
	Shooter->SetActorLocation(FVector(Zone->ZoneRadius + Zone->EngageKeepDistance + 1000.0f, 0.0f, 100.0f));
	TestFalse(TEXT("Beyond the keep distance the attacker is no longer hostile"), AI->IsHostile(Shooter));
	const double InitialReturnDeadline = AI->ReturnHomeUntil;
	Raider->SetActorLocation(Raider->GetActorLocation() + FVector(400.0, 0.0, 0.0));
	TestTrue(TEXT("Home moves are retried within the return window"),
		AI->UpdateHomeReturn(*Zone, *Raider, Now + 1.0));
	TestTrue(TEXT("Making progress extends the time allowed for a long return"),
		AI->ReturnHomeUntil > InitialReturnDeadline);
	TestFalse(TEXT("The world without a nav mesh cannot start the home move"),
		AI->GetMoveStatus() == EPathFollowingStatus::Moving);
	TestFalse(TEXT("An unreachable home stops being retried at the deadline"),
		AI->UpdateHomeReturn(*Zone, *Raider, AI->ReturnHomeUntil));
	TestFalse(TEXT("A failed return resumes normal AI"), AI->bPausedForPursuit);
	Shooter->SetActorLocation(FVector(-700.0, 0.0, 100.0));
	UPDGE_Damage::ApplyDamage(*Shooter->GetAbilitySystemComponent(), *Raider->GetAbilitySystemComponent(), 10.0f, Shooter);
	TestEqual(TEXT("A hit from inside identifies the shooter"), AI->PursuitTarget.Get(), static_cast<APawn*>(Shooter));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderFaceTattooTest,
	"PADO.AI.Raider.FaceTattoo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderFaceTattooTest::RunTest(const FString& Parameters)
{
	// 무작위 선택 규칙: 목록이 비거나 '문신 없음' 확률 1이면 없음, 0이면 모든 번호가 고르게 나온다.
	const FRandomStream Random(1234);
	TestEqual(TEXT("No tattoos means no tattoo"), UPDRaiderStatsComponent::PickFaceTattoo(0, 0.0f, Random), INDEX_NONE);
	TestEqual(TEXT("No-tattoo chance 1 always gives none"), UPDRaiderStatsComponent::PickFaceTattoo(6, 1.0f, Random), INDEX_NONE);
	TSet<int32> Seen;
	bool bInRange = true;
	for (int32 Draw = 0; Draw < 300; ++Draw)
	{
		const int32 Pick = UPDRaiderStatsComponent::PickFaceTattoo(6, 0.0f, Random);
		bInRange &= Pick >= 0 && Pick < 6;
		Seen.Add(Pick);
	}
	TestTrue(TEXT("No-tattoo chance 0 always picks a listed tattoo"), bInRange);
	TestEqual(TEXT("Every tattoo can be picked"), Seen.Num(), 6);
	int32 NoTattooCount = 0;
	for (int32 Draw = 0; Draw < 1000; ++Draw)
	{
		NoTattooCount += UPDRaiderStatsComponent::PickFaceTattoo(6, 0.2f, Random) == INDEX_NONE;
	}
	TestTrue(TEXT("No-tattoo chance 0.2 gives about one in five"), NoTattooCount > 140 && NoTattooCount < 260);

	// 일반 약탈자 데이터의 문신 슬롯이 실제 얼굴 메시에 있고 재질이 비어 있지 않은지(재조립·재질 재생성 뒤 확인용).
	const UPDRaiderStatsData* Grunt = LoadObject<UPDRaiderStatsData>(nullptr,
		TEXT("/Game/PADO/AI/BluePrints/Raider/DA_RaiderStats_Grunt.DA_RaiderStats_Grunt"));
	const UPDRaiderStatsData* Boss = LoadObject<UPDRaiderStatsData>(nullptr,
		TEXT("/Game/PADO/AI/BluePrints/Raider/DA_RaiderStats_Boss.DA_RaiderStats_Boss"));
	USkeletalMesh* FaceMesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/PADO/MHC/Raider/Grunt/RaiderGrunt/Face/SKM_MHC_RaiderGrunt_FaceMesh.SKM_MHC_RaiderGrunt_FaceMesh"));
	if (!TestNotNull(TEXT("Grunt stats"), Grunt) || !TestNotNull(TEXT("Boss stats"), Boss) ||
		!TestNotNull(TEXT("Grunt face mesh"), FaceMesh)) return false;
	TestEqual(TEXT("The boss keeps its own face"), Boss->FaceTattoos.Num(), 0);
	TestEqual(TEXT("Grunts have six tattoos"), Grunt->FaceTattoos.Num(), 6);
	USkeletalMeshComponent* Face = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	Face->SetSkeletalMeshAsset(FaceMesh);
	for (int32 Index = 0; Index < Grunt->FaceTattoos.Num(); ++Index)
	{
		const FPDRaiderFaceTattoo& Tattoo = Grunt->FaceTattoos[Index];
		TestEqual(FString::Printf(TEXT("Tattoo %d covers the three skin slots"), Index + 1), Tattoo.SlotMaterials.Num(), 3);
		TestEqual(FString::Printf(TEXT("Tattoo %d changes every listed slot"), Index + 1),
			UPDRaiderStatsComponent::ApplyFaceTattoo(*Face, Tattoo), Tattoo.SlotMaterials.Num());
		for (const TPair<FName, TObjectPtr<UMaterialInterface>>& Slot : Tattoo.SlotMaterials)
		{
			TestTrue(FString::Printf(TEXT("Tattoo %d slot %s shows its material"), Index + 1, *Slot.Key.ToString()),
				Slot.Value && Face->GetMaterial(Face->GetMaterialIndex(Slot.Key)) == Slot.Value);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRaiderBoundaryTest,
	"PADO.AI.Raider.Boundary", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDRaiderBoundaryTest::RunTest(const FString& Parameters)
{
	PDRaiderTests::FWorldScope Scope;
	if (!TestNotNull(TEXT("World"), Scope.World)) return false;
	UWorld& World = *Scope.World;
	APDRaiderZone* Zone = World.SpawnActor<APDRaiderZone>();
	if (!TestNotNull(TEXT("Zone"), Zone)) return false;
	Zone->ZoneRadius = 1000.0f;
	const FPDRaiderTerritoryStats Defaults;
	const auto SpawnRaider = [&World](const FVector& Location)
	{
		const FTransform Transform(FRotator::ZeroRotator, Location);
		APDRangedEnemy* Pawn = World.SpawnActorDeferred<APDRangedEnemy>(APDRangedEnemy::StaticClass(), Transform,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		APDRaiderTerritoryController* Controller = World.SpawnActor<APDRaiderTerritoryController>();
		if (!Pawn || !Controller) return static_cast<APDRaiderTerritoryController*>(nullptr);
		Pawn->AutoPossessAI = EAutoPossessAI::Disabled;
		Pawn->FinishSpawning(Transform);
		Pawn->DispatchBeginPlay();
		Controller->Possess(Pawn);
		return Controller;
	};
	const auto SpawnPlayer = [&World](const FVector& Location)
	{
		ATPSCharacterBase* Body = PDCharacterTestUtils::SpawnPlayerCharacter(&World, Location);
		APlayerController* Player = World.SpawnActor<APlayerController>();
		if (!Body || !Body->GetPlayerState() || !Player) return static_cast<ATPSCharacterBase*>(nullptr);
		Player->PlayerState = Body->GetPlayerState();
		Player->PlayerState->SetOwner(Player);
		Player->Possess(Body);
		return Body;
	};
	APDRaiderTerritoryController* AI = SpawnRaider(FVector(900.0, 0.0, 100.0));
	APDRaiderTerritoryController* Left = SpawnRaider(FVector(700.0, 300.0, 100.0));
	APDRaiderTerritoryController* Right = SpawnRaider(FVector(700.0, -300.0, 100.0));
	ATPSCharacterBase* Enemy = SpawnPlayer(FVector(500.0, 0.0, 100.0));
	ATPSCharacterBase* Passerby = SpawnPlayer(FVector(1500.0, 800.0, 100.0));
	if (!AI || !Left || !Right || !Enemy || !Passerby) return false;
	Zone->RegisterRaidersInZone();
	APDRangedEnemy* Raider = CastChecked<APDRangedEnemy>(AI->GetPawn());

	// 가장자리 허용치: 경계를 조금 넘은 약탈자도 적을 유지한다(뭉쳐서 밀렸을 때 등을 돌리지 않게).
	TestTrue(TEXT("A player inside the zone is an enemy"), AI->IsHostile(Enemy));
	Raider->SetActorLocation(FVector(1000.0f + Defaults.EdgeTolerance - 20.0f, 0.0f, 100.0f));
	TestTrue(TEXT("A raider pushed just past the boundary keeps its target"), AI->IsHostile(Enemy));
	Raider->SetActorLocation(FVector(1000.0f + Defaults.EdgeTolerance + 30.0f, 0.0f, 100.0f));
	TestFalse(TEXT("Beyond the tolerance the raider does not fight from outside"), AI->IsHostile(Enemy));
	Raider->SetActorLocation(FVector(900.0, 0.0, 100.0));

	// 결정 A: 구역에 들어왔던 적은 구역 밖 유지 거리 안에서도 계속 적, 그냥 지나가는 플레이어는 무시.
	Enemy->SetActorLocation(FVector(1500.0, 0.0, 100.0));
	TestTrue(TEXT("An enemy that entered the zone stays an enemy just outside it"), AI->IsHostile(Enemy));
	TestFalse(TEXT("A player who never entered is ignored outside the zone"), AI->IsHostile(Passerby));
	Enemy->SetActorLocation(FVector(1000.0f + Zone->EngageKeepDistance + 500.0f, 0.0f, 100.0f));
	TestFalse(TEXT("Beyond the keep distance the enemy is no longer fought"), AI->IsHostile(Enemy));

	// 같은 사수를 상대하는 약탈자는 가장자리 자리를 나눠 갖는다.
	Enemy->SetActorLocation(FVector(3000.0, 0.0, 100.0));
	for (APDRaiderTerritoryController* Guard : {AI, Left, Right}) Guard->BoundaryAttacker = Enemy;
	const FVector Middle = AI->GetBoundaryEdge(*Zone, *Raider, *Enemy);
	const FVector LeftEdge = Left->GetBoundaryEdge(*Zone, *CastChecked<APDRangedEnemy>(Left->GetPawn()), *Enemy);
	const FVector RightEdge = Right->GetBoundaryEdge(*Zone, *CastChecked<APDRangedEnemy>(Right->GetPawn()), *Enemy);
	TestTrue(TEXT("The middle raider takes the spot facing the shooter"), FMath::Abs(Middle.Y) < 5.0f);
	TestTrue(TEXT("Raiders keep their sides along the boundary"), LeftEdge.Y > 0.0f && RightEdge.Y < 0.0f);
	TestTrue(TEXT("Neighboring spots are the spacing apart"),
		FMath::IsNearlyEqual(FVector::Dist2D(Middle, LeftEdge), Defaults.BoundarySpacing, 10.0f) &&
		FMath::IsNearlyEqual(FVector::Dist2D(Middle, RightEdge), Defaults.BoundarySpacing, 10.0f));
	TestTrue(TEXT("Every spot stays inside the zone"), Zone->ContainsLocation(Middle) &&
		Zone->ContainsLocation(LeftEdge) && Zone->ContainsLocation(RightEdge));
	for (APDRaiderTerritoryController* Guard : {AI, Left, Right}) Guard->BoundaryAttacker.Reset();

	// 반응 달리기: 사수를 쫓는 동안 반응 속도로 뛰고, 끝나면 원래 속도. 이미 더 빠르면 늦추지 않는다.
	UCharacterMovementComponent* Movement = Raider->GetCharacterMovement();
	Movement->MaxWalkSpeed = 300.0f;
	AI->PursuitTarget = Enemy;
	AI->bPausedForPursuit = true;
	AI->UpdateReactionRun();
	TestTrue(TEXT("A raider chasing a shooter runs at the reaction speed"), FMath::IsNearlyEqual(Movement->MaxWalkSpeed, 450.0f, 1.0f));
	AI->PursuitTarget.Reset();
	AI->bPausedForPursuit = false;
	AI->UpdateReactionRun();
	TestTrue(TEXT("The normal speed returns after the reaction"), FMath::IsNearlyEqual(Movement->MaxWalkSpeed, 300.0f, 1.0f));
	Movement->MaxWalkSpeed = 600.0f;
	AI->PursuitTarget = Enemy;
	AI->bPausedForPursuit = true;
	AI->UpdateReactionRun();
	TestTrue(TEXT("A raider already faster is not slowed down"), FMath::IsNearlyEqual(Movement->MaxWalkSpeed, 600.0f, 1.0f));
	AI->PursuitTarget.Reset();
	AI->bPausedForPursuit = false;
	AI->UpdateReactionRun();

	// 다른 대상과 교전 중에 표적을 바꾸면 시선과 몸 방향이 새 표적으로 바뀐다(옆을 보며 쏘지 않게).
	AI->CurrentTarget = Passerby;
	AI->BeginCombatFocus();
	Movement->bUseControllerDesiredRotation = false;
	Movement->bOrientRotationToMovement = true;
	AI->FocusOnTarget(*Enemy);
	TestEqual(TEXT("Switching targets during a fight re-points the focus"), AI->GetFocusActor(), static_cast<AActor*>(Enemy));
	TestTrue(TEXT("The body turns toward the focus even after a task restored orient-to-movement"),
		Movement->bUseControllerDesiredRotation && !Movement->bOrientRotationToMovement);
	AI->EndCombatFocus();

	// 보스 외침: 같은 사수에 대한 경계가 이어지는 동안 한 번만(숨은 뒤 다시 쏘기 시작해도 다시 외치지 않게).
	AI->CurrentTarget = nullptr;
	Enemy->SetActorLocation(FVector(3000.0, 0.0, 100.0));
	AI->PursueUnderFire(*Enemy);
	TestEqual(TEXT("An outside shooter starts a boundary guard"), AI->BoundaryAttacker.Get(), static_cast<APawn*>(Enemy));
	TestTrue(TEXT("The first call in a guard shouts"), AI->ClaimBackupShout(*Enemy));
	TestFalse(TEXT("Later hits from the same shooter do not shout again"), AI->ClaimBackupShout(*Enemy));
	AI->EndBoundaryGuard(*Raider, false);
	TestTrue(TEXT("Without a guard against the shooter only the cooldown limits the shout"), AI->ClaimBackupShout(*Enemy));
	AI->PursueUnderFire(*Enemy);
	TestTrue(TEXT("A new guard against the same shooter shouts again"), AI->ClaimBackupShout(*Enemy));
	AI->EndBoundaryGuard(*Raider, false);
	return true;
}

#endif
