#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AIController.h"
#include "AI/Boss/Hunter/PDHunter.h"
#include "AI/Boss/Hunter/PDHunterTrap.h"
#include "AI/Boss/Hunter/PDHunterTrapComponent.h"
#include "Components/BoxComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Tests/PDTestWorldUtils.h"
#include "TimerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDHunterTrapLandingTest, "PADO.AI.Hunter.TrapLanding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/**
 * 덫 착지 판정(경사·지지면·설치 표면)과 실제 착지 처리.
 * 대역: 실제 비행 대신 덫 Body와 같은 모양·채널·응답으로 쓸어 얻은 충돌 결과를 넣고 정지 처리(HandleProjectileStop)를 직접 부른다.
 * 대역: 나무·가지는 상자 충돌, Foliage는 컴포넌트 종류 판정만 확인한다(실제 Foliage 인스턴스 충돌·나무 에셋은 PIE 확인).
 * 범위 밖: ProjectileMovement 비행·반복 정지 알림의 실제 발생 빈도, EQS 후보, 복제 결과, 프레임 비용.
 */
bool FPDHunterTrapLandingTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Trap landing world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	auto SpawnBox = [World](const FVector& Location, const FVector& Extent, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Actor->SetRootComponent(Box);
		Box->RegisterComponent();
		Actor->SetActorLocationAndRotation(Location, Rotation);
		return Box;
	};

	// 판정 기준이 되는 덫(실제 착지)과 기본 객체(투척 예측).
	APDHunterTrap* Judge = World->SpawnActor<APDHunterTrap>(FVector(0, 0, -5000), FRotator::ZeroRotator, Spawn);
	const APDHunterTrap* Defaults = GetDefault<APDHunterTrap>();
	if (!TestNotNull(TEXT("Judge trap"), Judge)) return false;
	const TArray<AActor*> NoIgnore;

	// 실제 비행 충돌 대역: 덫 Body와 같은 상자·채널·응답으로 쓴다.
	auto Drop = [World, Judge](const FVector& From, const FVector& To)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PDHunterTrapLandingTest), false);
		Params.AddIgnoredActor(Judge);
		World->SweepSingleByChannel(Hit, From, To, FQuat::Identity, Judge->Body->GetCollisionObjectType(),
			FCollisionShape::MakeBox(Judge->Body->GetUnscaledBoxExtent()), Params,
			FCollisionResponseParams(Judge->Body->GetCollisionResponseToChannels()));
		return Hit;
	};
	auto Validate = [World, &NoIgnore](const APDHunterTrap& Trap, const FHitResult& Hit)
	{
		FTransform Landing;
		return Trap.ValidateLanding(*World, Hit, NoIgnore, Landing);
	};
	using EResult = EPDHunterTrapLandingResult;

	// 평지(윗면 z=0)·허용 경사 20도·급경사 60도.
	SpawnBox(FVector(0, 0, -50), FVector(500, 500, 50));
	SpawnBox(FVector(3000, 0, 0), FVector(500, 500, 50), FRotator(20, 0, 0));
	SpawnBox(FVector(6000, 0, 0), FVector(500, 500, 50), FRotator(60, 0, 0));
	const FHitResult FlatHit = Drop(FVector(0, 0, 100), FVector(0, 0, -100));
	const FHitResult GentleHit = Drop(FVector(3000, 0, 300), FVector(3000, 0, -300));
	const FHitResult SteepHit = Drop(FVector(6000, 0, 400), FVector(6000, 0, -400));
	// 줄기·벽: 옆에서 부딪힌다.
	SpawnBox(FVector(9000, 0, 200), FVector(20, 20, 200));
	const FHitResult TrunkHit = Drop(FVector(8800, 0, 150), FVector(9100, 0, 150));
	// 수평 가지: 위는 평평하지만 아래에 바닥이 없고 폭이 덫보다 좁다.
	SpawnBox(FVector(12000, 0, 300), FVector(150, 4, 4));
	const FHitResult BranchHit = Drop(FVector(12000, 0, 400), FVector(12000, 0, 200));
	// 턱 끝: 중심은 윗단, 가장자리는 50cm 아래 아랫단 위.
	SpawnBox(FVector(14500, 0, -50), FVector(500, 500, 50));
	SpawnBox(FVector(15500, 0, -100), FVector(500, 500, 50));
	const FHitResult LedgeHit = Drop(FVector(14990, 0, 100), FVector(14990, 0, -100));
	// 낮은 턱: 중심은 윗단, 가장자리는 20cm 아래(허용 높이 차 25cm 안).
	SpawnBox(FVector(17500, 0, -50), FVector(500, 500, 50));
	SpawnBox(FVector(18500, 0, -60), FVector(500, 500, 40));
	const FHitResult LowStepHit = Drop(FVector(17995, 0, 100), FVector(17995, 0, -100));
	TestTrue(TEXT("Landing hits exist"), FlatHit.bBlockingHit && GentleHit.bBlockingHit && SteepHit.bBlockingHit
		&& TrunkHit.bBlockingHit && BranchHit.bBlockingHit && LedgeHit.bBlockingHit && LowStepHit.bBlockingHit);

	FTransform FlatLanding;
	TestEqual(TEXT("Flat floor is valid"), Judge->ValidateLanding(*World, FlatHit, NoIgnore, FlatLanding), EResult::Valid);
	TestTrue(TEXT("Flat landing rests on the floor"), FMath::IsNearlyEqual(FlatLanding.GetLocation().Z, 5.0, 1.0));
	TestEqual(TEXT("Allowed slope is valid"), Validate(*Judge, GentleHit), EResult::Valid);
	TestEqual(TEXT("Steep slope is rejected"), Validate(*Judge, SteepHit), EResult::TooSteep);
	TestEqual(TEXT("Trunk side is rejected"), Validate(*Judge, TrunkHit), EResult::TooSteep);
	TestEqual(TEXT("A level branch without full support is rejected"), Validate(*Judge, BranchHit), EResult::EdgeUnsupported);
	TestEqual(TEXT("A ledge edge with a large drop is rejected"), Validate(*Judge, LedgeHit), EResult::EdgeUnsupported);
	TestEqual(TEXT("Support gap allowance is 25cm"), Judge->MaxSupportGapCm, 25.0f);
	TestEqual(TEXT("A low step within the gap is valid"), Validate(*Judge, LowStepHit), EResult::Valid);

	// 투척 예측(기본 객체)과 실제 착지(덫)가 같은 결과를 낸다.
	for (const FHitResult* Hit : {&FlatHit, &GentleHit, &SteepHit, &TrunkHit, &BranchHit, &LedgeHit, &LowStepHit})
	{
		TestEqual(TEXT("Prediction and landing share the same rule"), Validate(*Defaults, *Hit), Validate(*Judge, *Hit));
	}

	// 공중(지지면 없음)·관통.
	FHitResult Floating = FlatHit;
	Floating.ImpactPoint.Z += 100.0f;
	Floating.Location.Z += 100.0f;
	TestEqual(TEXT("A floating contact has no support"), Validate(*Judge, Floating), EResult::NoSupport);
	FHitResult Penetrating = FlatHit;
	Penetrating.bStartPenetrating = true;
	TestEqual(TEXT("A penetrating hit is rejected"), Validate(*Judge, Penetrating), EResult::Embedded);
	// 투척 뒤 환경이 바뀌어 덫 자리에 기둥이 생기면 같은 충돌도 다시 거른다.
	UBoxComponent* Post = SpawnBox(FVector(10, 10, 25), FVector(3, 3, 25));
	TestEqual(TEXT("A collider inside the footprint is rejected"), Validate(*Judge, FlatHit), EResult::Embedded);
	Post->GetOwner()->Destroy();
	TestEqual(TEXT("Removing the collider restores the landing"), Validate(*Judge, FlatHit), EResult::Valid);

	// 설치 금지 표면: 수평이어도 태그(액터·컴포넌트)로 제외한다.
	UBoxComponent* TaggedActorFloor = SpawnBox(FVector(21000, 0, -50), FVector(500, 500, 50));
	TaggedActorFloor->GetOwner()->Tags.Add(Judge->NonPlaceableSurfaceTag);
	TestEqual(TEXT("Actor tag blocks placement"), Validate(*Judge, Drop(FVector(21000, 0, 100), FVector(21000, 0, -100))),
		EResult::NonPlaceableSurface);
	UBoxComponent* TaggedComponentFloor = SpawnBox(FVector(24000, 0, -50), FVector(500, 500, 50));
	TaggedComponentFloor->ComponentTags.Add(Judge->NonPlaceableSurfaceTag);
	TestEqual(TEXT("Component tag blocks placement"), Validate(*Judge, Drop(FVector(24000, 0, 100), FVector(24000, 0, -100))),
		EResult::NonPlaceableSurface);

	// 지정 메시(나무 메시 목록 대역: 엔진 Cube)는 금지, 허용 태그가 있으면 허용.
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		AActor* Platform = World->SpawnActor<AActor>();
		UStaticMeshComponent* PlatformMesh = NewObject<UStaticMeshComponent>(Platform);
		PlatformMesh->SetStaticMesh(Cube);
		PlatformMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Platform->SetRootComponent(PlatformMesh);
		PlatformMesh->RegisterComponent();
		Platform->SetActorLocation(FVector(27000, 0, -50));
		Platform->SetActorScale3D(FVector(10, 10, 1));
		const FHitResult PlatformHit = Drop(FVector(27000, 0, 100), FVector(27000, 0, -100));
		TestEqual(TEXT("An ordinary mesh platform is valid"), Validate(*Judge, PlatformHit), EResult::Valid);
		Judge->NonPlaceableMeshes = {TSoftObjectPtr<UStaticMesh>(Cube)};
		TestEqual(TEXT("A listed mesh is rejected"), Validate(*Judge, PlatformHit), EResult::NonPlaceableSurface);
		PlatformMesh->ComponentTags.Add(Judge->PlaceableSurfaceTag);
		TestEqual(TEXT("The allow tag overrides the mesh list"), Validate(*Judge, PlatformHit), EResult::Valid);
		Judge->NonPlaceableMeshes.Reset();
	}
	else
	{
		AddWarning(TEXT("Engine cube mesh is unavailable; mesh-list cases were skipped"));
	}

	// Foliage: 기본은 칠한 Foliage에도 설치한다. 거부 옵션을 켜면 칠한 Foliage 컴포넌트만 금지하고 일반 HISM(플랫폼·도로 타일)은 허용한다.
	// 컴포넌트 종류 판정만 본다.
	AActor* InstanceOwner = World->SpawnActor<AActor>();
	FHitResult InstanceHit;
	InstanceHit.bBlockingHit = true;
	InstanceHit.HitObjectHandle = FActorInstanceHandle(InstanceOwner);
	InstanceHit.Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(InstanceOwner);
	TestTrue(TEXT("A plain HISM surface stays placeable"), Judge->IsPlaceableSurface(InstanceHit));
	if (UClass* FoliageClass = FindObject<UClass>(nullptr, TEXT("/Script/Foliage.FoliageInstancedStaticMeshComponent")))
	{
		InstanceHit.Component = NewObject<UPrimitiveComponent>(InstanceOwner, FoliageClass);
		TestFalse(TEXT("Foliage is accepted by default"), Judge->bRejectFoliageInstances);
		TestTrue(TEXT("A painted foliage surface is placeable by default"), Judge->IsPlaceableSurface(InstanceHit));
		Judge->bRejectFoliageInstances = true;
		TestFalse(TEXT("A painted foliage surface is not placeable when rejected"), Judge->IsPlaceableSurface(InstanceHit));
		Judge->bRejectFoliageInstances = false;
	}
	else
	{
		AddWarning(TEXT("Foliage module is not loaded; the foliage case was skipped"));
	}

	// 던진 사냥꾼에게 붙은 장비는 지지면이 아니다.
	AActor* Thrower = World->SpawnActor<AActor>(FVector(30000, 0, 500), FRotator::ZeroRotator, Spawn);
	UBoxComponent* ThrowerRoot = NewObject<UBoxComponent>(Thrower);
	Thrower->SetRootComponent(ThrowerRoot);
	ThrowerRoot->RegisterComponent();
	UBoxComponent* Equipment = SpawnBox(FVector(30000, 0, -50), FVector(100, 100, 50));
	Equipment->GetOwner()->AttachToActor(Thrower, FAttachmentTransformRules::KeepWorldTransform);
	TArray<AActor*> ThrowerIgnored;
	APDHunterTrap::GetThrowerIgnoredActors(Thrower, ThrowerIgnored);
	TestTrue(TEXT("Attached equipment is ignored"), ThrowerIgnored.Contains(Equipment->GetOwner()) && ThrowerIgnored.Contains(Thrower));
	FTransform IgnoredLanding;
	TestEqual(TEXT("Thrower equipment is not support"),
		Judge->ValidateLanding(*World, Drop(FVector(30000, 0, 100), FVector(30000, 0, -100)), ThrowerIgnored, IgnoredLanding),
		EResult::NoSupport);

	// 실제 착지 처리: 덫 수를 세는 사냥꾼 투척 컴포넌트에 등록한다.
	auto* Hunter = World->SpawnActorDeferred<APDHunter>(APDHunter::StaticClass(), FTransform(FVector(0, 0, -3000)));
	Hunter->AutoPossessAI = EAutoPossessAI::Disabled;
	Hunter->FinishSpawning(FTransform(FVector(0, 0, -3000)));
	UPDHunterTrapComponent* Traps = Hunter->GetTrapComponent();
	APDHunterTrap* Valid = World->SpawnActor<APDHunterTrap>(FlatHit.Location, FRotator::ZeroRotator, Spawn);
	APDHunterTrap* Invalid = World->SpawnActor<APDHunterTrap>(BranchHit.Location, FRotator::ZeroRotator, Spawn);
	if (!TestTrue(TEXT("Landing traps"), Valid && Invalid)) return false;
	Traps->Traps.Add(Valid);
	Traps->Traps.Add(Invalid);
	TestEqual(TEXT("Both flying traps are counted"), Traps->CountTraps(), 2);

	// 유효한 바닥: 활성화 대기로 넘어가고 위치를 지지면에 맞춘다. 반복 정지 알림은 대기 시간을 다시 세지 않는다.
	Valid->HandleProjectileStop(FlatHit);
	TestEqual(TEXT("A valid landing starts arming"), Valid->GetTrapState(), EPDHunterTrapState::Arming);
	TestTrue(TEXT("The landing is corrected onto the support"), Valid->GetActorLocation().Equals(FlatLanding.GetLocation(), 1.0f));
	const float ArmingStartedAt = Valid->GetStateServerTime();
	PDTestWorldUtils::AdvanceTimers(*World, Valid->ArmSeconds * 0.4f); // 활성화 전에 같은 정지 알림을 다시 보낸다.
	Valid->HandleProjectileStop(FlatHit);
	TestEqual(TEXT("A repeated stop keeps the state time"), Valid->GetStateServerTime(), ArmingStartedAt);
	TestTrue(TEXT("A repeated stop does not restart arming"),
		World->GetTimerManager().GetTimerRemaining(Valid->StateTimer) < Valid->ArmSeconds * 0.7f);

	// 유효하지 않은 충돌: 활성화하지 않고 제거한다. 반복 알림도 다른 처리를 하지 않는다.
	Invalid->HandleProjectileStop(BranchHit);
	TestTrue(TEXT("An invalid landing removes the trap"), !IsValid(Invalid) || Invalid->IsActorBeingDestroyed());
	TestEqual(TEXT("A removed trap never arms"), Invalid->GetTrapState(), EPDHunterTrapState::Flying);
	Invalid->HandleProjectileStop(BranchHit);
	TestEqual(TEXT("A repeated stop on a removed trap changes nothing"), Invalid->GetTrapState(), EPDHunterTrapState::Flying);
	TestEqual(TEXT("A removed trap leaves the count"), Traps->CountTraps(), 1);

	// 기존 활성화 흐름: 대기 시간이 지나면 활성화되고 압력판 겹침을 켠다.
	PDTestWorldUtils::AdvanceTimers(*World, Valid->ArmSeconds);
	TestEqual(TEXT("A landed trap arms after the delay"), Valid->GetTrapState(), EPDHunterTrapState::Armed);
	TestTrue(TEXT("An armed trap listens for players"), Valid->Trigger->GetGenerateOverlapEvents());
	return true;
}

#endif
